/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include <zephyr/toolchain.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/util.h>

#include "util/util.h"
#include "util/mem.h"
#include "util/memq.h"

#include "hal/ccm.h"
#include "hal/radio.h"

#include "pdu_df.h"
#include "pdu_vendor.h"
#include "pdu.h"

#include "lll.h"
#include "lll_conn_iso.h"

#include "lll_hdt_internal.h"

#include "hal/debug.h"

/* Control Header field bit positions, transmitted least significant bit first */
#define HDT_CH_HPA_A_MASK      BIT_MASK(16U)
#define HDT_CH_NESN_POS        16U
#define HDT_CH_PFI_POS         19U
#define HDT_CH_RI_POS          20U
#define HDT_CH_RI_MASK         BIT_MASK(3U)
#define HDT_CH_PDU_CTRL_POS    24U
#define HDT_CH_PDU_CTRL_MASK   BIT_MASK(9U)
#define HDT_CH_HEC_C_POS       33U
#define HDT_CH_HEC_C_MASK      BIT_MASK(24U)

/* PDU Control field MD/CIE and SNR fields in the short format */
#define HDT_PDU_CTRL_MD_CIE    BIT(0)
#define HDT_PDU_CTRL_SNR_POS   4U
#define HDT_PDU_CTRL_SNR_MASK  BIT_MASK(5U)

/* Initial Portion fields for ACL and CIS packets in packet format 0 */
#define HDT_INIT_XHP           BIT(0)
#define HDT_INIT_RXPP          BIT(1)
#define HDT_INIT_MD_CIE_POS    2U
#define HDT_INIT_SN_POS        3U
#define HDT_INIT_LLID_POS      6U

/* PDU Header Zone maximum length, excluding HEC-P */
#define HDT_HZ_LEN_MAX         63U

/* Extended Header flag bits octet Additional Flags Follow bit, and the
 * feature numbers of the extended header features for packets sent on an ACL
 * and on a CIS, Core v7.0 Vol 6, Part B, Tables 2.56 and 2.57.
 */
#define HDT_XH_AFF             BIT(0)
#define HDT_XH_FEAT_LEN        1U
#define HDT_XH_FEAT_LQ         2U
#define HDT_XH_FEAT_CIS_NPI    3U
#define HDT_XH_FEAT_ACL_STOP   4U
#define HDT_XH_FEAT_ACL_NPI    5U
#define HDT_XH_FEAT_LEN_SIZE   1U
#define HDT_XH_FEAT_LQ_SIZE    2U
#define HDT_XH_FEAT_PER_OCTET  7U
#define HDT_XH_FLAGS_OCTETS_MAX 4U

/* Link Quality feature data SNR and Preferred rate fields */
#define HDT_LQ_SNR_MASK        BIT_MASK(5U)
#define HDT_LQ_RATE_POS        5U

/* Reflected polynomial x^24 + x^10 + x^9 + x^6 + x^4 + x^3 + x + 1 */
#define HDT_HEC_C_POLY_REFLECTED 0xDA6000U

/* ACL and CIS radio events do not overlap, hence the packet buffers are
 * shared.
 */
static uint8_t MALIGN(4) hdt_tx_pkt[LLL_HDT_PKT_SIZE_MAX];
static uint8_t MALIGN(4) hdt_rx_pkt[LLL_HDT_PKT_SIZE_MAX];

static uint32_t hdt_bit_reverse(uint32_t value, uint8_t bits)
{
	uint32_t result = 0U;

	for (uint8_t i = 0U; i < bits; i++) {
		if ((value & BIT(i)) != 0U) {
			result |= BIT(bits - 1U - i);
		}
	}

	return result;
}

static uint32_t hdt_hec_c_calc(uint64_t ch, const uint8_t *hpa)
{
	uint32_t state;

	/* Shift register position b preset with bit b of the HPA. The
	 * register is kept bit reversed so that it shifts right and its
	 * least significant bit (position 23) is transmitted first.
	 */
	state = hdt_bit_reverse(sys_get_le24(hpa), 24U);

	for (uint8_t i = 0U; i < HDT_CH_HEC_C_POS; i++) {
		const bool feedback = ((state ^ (uint32_t)(ch >> i)) & 1U) != 0U;

		state >>= 1;
		if (feedback) {
			state ^= HDT_HEC_C_POLY_REFLECTED;
		}
	}

	return state;
}

static uint32_t hdt_crc32_calc(const uint8_t *crc_init, const uint8_t *data, size_t len)
{
	uint32_t preset;
	uint32_t state;

	/* Bits 0 to 23 are CRCInit, bits 24 to 31 are bits 0 to 7 XOR 0xFF */
	preset = sys_get_le24(crc_init);
	preset |= ((preset & BIT_MASK(8U)) ^ BIT_MASK(8U)) << 24;

	/* Reflected CRC-32 (IEEE 802.3 polynomial) shift register state */
	state = hdt_bit_reverse(preset, 32U);

	/* crc32_ieee_update() complements the state on entry and exit */
	return ~crc32_ieee_update(~state, data, len);
}

static uint8_t hdt_xh_feat_size(bool is_cis, uint8_t feat)
{
	/* Feature data size, or UINT8_MAX for feature numbers not listed */
	switch (feat) {
	case HDT_XH_FEAT_LEN:
		return HDT_XH_FEAT_LEN_SIZE;
	case HDT_XH_FEAT_LQ:
		return HDT_XH_FEAT_LQ_SIZE;
	case HDT_XH_FEAT_CIS_NPI:
		return is_cis ? 0U : UINT8_MAX;
	case HDT_XH_FEAT_ACL_STOP:
	case HDT_XH_FEAT_ACL_NPI:
		return is_cis ? UINT8_MAX : 0U;
	default:
		return UINT8_MAX;
	}
}

static uint8_t hdt_hz_build(uint8_t *hz, const struct lll_hdt_hdr *hdr)
{
	uint8_t *ptr = &hz[PDU_HDT_INIT_SIZE];
	uint8_t init;

	init = (hdr->md_cie << HDT_INIT_MD_CIE_POS) | (hdr->sn << HDT_INIT_SN_POS) |
	       (hdr->ll_id << HDT_INIT_LLID_POS);

	/* Rx Portion */
	if (hdr->has_rx != 0U) {
		init |= HDT_INIT_RXPP;

		*ptr++ = hdr->rx_map;
		for (uint8_t k = 0U; k < LLL_HDT_WIN_MAX; k++) {
			const uint8_t rx_ack = LLL_HDT_RXACK_GET(hdr->rx_map, k);

			if (rx_ack == LLL_HDT_RXACK_BITMAP8) {
				*ptr++ = (uint8_t)hdr->rx_bitmap[k];
			} else if (rx_ack == LLL_HDT_RXACK_BITMAP16) {
				sys_put_le16(hdr->rx_bitmap[k], ptr);
				ptr += sizeof(uint16_t);
			}
		}
	}

	/* Extended Header, the feature data length feature is included in all
	 * packet format 0 packets that contain an Extended Header.
	 */
	if ((hdr->npi != 0U) || (hdr->stop != 0U) || (hdr->has_lq != 0U)) {
		uint8_t *len_ptr;
		uint8_t flags;

		init |= HDT_INIT_XHP;

		flags = BIT(HDT_XH_FEAT_LEN);
		if (hdr->has_lq != 0U) {
			flags |= BIT(HDT_XH_FEAT_LQ);
		}
		if (hdr->is_cis != 0U) {
			if (hdr->npi != 0U) {
				flags |= BIT(HDT_XH_FEAT_CIS_NPI);
			}
		} else {
			if (hdr->stop != 0U) {
				flags |= BIT(HDT_XH_FEAT_ACL_STOP);
			}
			if (hdr->npi != 0U) {
				flags |= BIT(HDT_XH_FEAT_ACL_NPI);
			}
		}

		*ptr++ = flags;
		len_ptr = ptr++;
		*len_ptr = HDT_XH_FEAT_LEN_SIZE;

		if (hdr->has_lq != 0U) {
			*ptr++ = (uint8_t)hdr->lq.rssi;
			*ptr++ = (hdr->lq.snr & HDT_LQ_SNR_MASK) |
				 (hdr->lq.rate << HDT_LQ_RATE_POS);
			*len_ptr += HDT_XH_FEAT_LQ_SIZE;
		}
	}

	hz[0] = init;

	return ptr - hz;
}

uint8_t *lll_hdt_tx_pkt_get(void)
{
	return hdt_tx_pkt;
}

uint8_t *lll_hdt_rx_pkt_get(void)
{
	/* Length is zero unless a packet is received */
	hdt_rx_pkt[1] = 0U;

	return hdt_rx_pkt;
}

void lll_hdt_tx_pkt_build(const uint8_t *hpa, const uint8_t *crc_init,
			  const struct lll_hdt_hdr *hdr, const uint8_t *payload)
{
	uint8_t *ch_ptr = &hdt_tx_pkt[LLL_HDT_PKT_RADIO_HDR_SIZE];
	uint8_t len;
	uint64_t ch;

	ch = sys_get_le16(&hpa[3]);
	ch |= (uint64_t)hdr->nesn << HDT_CH_NESN_POS;

	if (hdr->is_short != 0U) {
		/* Short format, no PDU Header Zone or Payload Zone */
		uint16_t pdu_ctrl;

		pdu_ctrl = (uint16_t)hdr->snr << HDT_PDU_CTRL_SNR_POS;
		if (hdr->md_cie != 0U) {
			pdu_ctrl |= HDT_PDU_CTRL_MD_CIE;
		}

		ch |= (uint64_t)LLL_HDT_RI_SHORT << HDT_CH_RI_POS;
		ch |= (uint64_t)pdu_ctrl << HDT_CH_PDU_CTRL_POS;

		len = PDU_HDT_CTRL_HDR_SIZE;
	} else {
		uint8_t *hz = &ch_ptr[PDU_HDT_CTRL_HDR_SIZE];
		uint16_t hz_pz_len;
		uint8_t hz_len;
		uint16_t len_pz;
		uint32_t crc;
		uint8_t ri;

		hz_len = hdt_hz_build(hz, hdr);

		/* Packet format 0, PDU Control is the length of the PDU Header
		 * Zone and Payload Zone. Null PDU has an empty Payload Zone.
		 */
		len_pz = (hdr->npi != 0U) ? 0U : hdr->len;
		hz_pz_len = hz_len + len_pz;
		LL_ASSERT_DBG((PDU_HDT_CTRL_HDR_SIZE + hz_pz_len + PDU_HDT_CRC_SIZE) <=
			      UINT8_MAX);

		ri = (hdr->ri != LLL_HDT_RI_SHORT) ? hdr->ri : LLL_HDT_RI_2M;
		ch |= (uint64_t)ri << HDT_CH_RI_POS;
		ch |= (uint64_t)hz_pz_len << HDT_CH_PDU_CTRL_POS;

		(void)memcpy(&hz[hz_len], payload, len_pz);

		crc = hdt_crc32_calc(crc_init, hz, hz_pz_len);
		sys_put_le32(crc, &hz[hz_pz_len]);

		len = PDU_HDT_CTRL_HDR_SIZE + hz_pz_len + PDU_HDT_CRC_SIZE;
	}

	ch |= (uint64_t)hdt_hec_c_calc(ch, hpa) << HDT_CH_HEC_C_POS;
	sys_put_le64(ch, ch_ptr);

	hdt_tx_pkt[0] = 0U;
	hdt_tx_pkt[1] = len;
	hdt_tx_pkt[2] = 0U;
}

static enum lll_hdt_rx_result hdt_rx_portion_parse(const uint8_t **ptr, const uint8_t *end,
						   struct lll_hdt_hdr *hdr)
{
	const uint8_t *p = *ptr;

	if (p >= end) {
		return LLL_HDT_RX_INVALID;
	}

	hdr->rx_map = *p++;

	for (uint8_t k = 0U; k < LLL_HDT_WIN_MAX; k++) {
		const uint8_t rx_ack = LLL_HDT_RXACK_GET(hdr->rx_map, k);

		if (rx_ack == LLL_HDT_RXACK_BITMAP8) {
			if (p >= end) {
				return LLL_HDT_RX_INVALID;
			}

			/* Omitted bits 8 to 15 are treated as being set */
			hdr->rx_bitmap[k] = 0xFF00U | *p++;
		} else if (rx_ack == LLL_HDT_RXACK_BITMAP16) {
			if ((p + sizeof(uint16_t)) > end) {
				return LLL_HDT_RX_INVALID;
			}

			hdr->rx_bitmap[k] = sys_get_le16(p);
			p += sizeof(uint16_t);
		} else {
			hdr->rx_bitmap[k] = (rx_ack == LLL_HDT_RXACK_ACK) ? UINT16_MAX : 0U;
		}
	}

	/* RxAck P+0 shall not be 0b01, and RxBitmap P+0 shall not have all
	 * bits set, NESN is increased instead.
	 */
	if ((LLL_HDT_RXACK_GET(hdr->rx_map, 0U) != LLL_HDT_RXACK_NONE) &&
	    (hdr->rx_bitmap[0] == UINT16_MAX)) {
		return LLL_HDT_RX_FMT_ERR;
	}

	*ptr = p;

	return LLL_HDT_RX_VALID;
}

static enum lll_hdt_rx_result hdt_xh_parse(const uint8_t **ptr, const uint8_t *end,
					   struct lll_hdt_hdr *hdr)
{
	const uint8_t *p = *ptr;
	const uint8_t *data;
	uint8_t octets = 0U;
	uint32_t flags = 0U;
	uint8_t feat_max;
	uint8_t xh_len;
	uint8_t flag;

	/* Flag bits octets */
	do {
		if ((p >= end) || (octets >= HDT_XH_FLAGS_OCTETS_MAX)) {
			return LLL_HDT_RX_INVALID;
		}

		flag = *p++;
		flags |= (uint32_t)(flag & ~HDT_XH_AFF) << (octets * HDT_XH_FEAT_PER_OCTET);
		octets++;
	} while ((flag & HDT_XH_AFF) != 0U);

	feat_max = octets * HDT_XH_FEAT_PER_OCTET;
	data = p;
	xh_len = 0U;

	/* Feature data, in numerical order of feature number */
	for (uint8_t feat = 1U; feat <= feat_max; feat++) {
		uint8_t size;

		if ((flags & BIT(feat)) == 0U) {
			continue;
		}

		size = hdt_xh_feat_size(hdr->is_cis != 0U, feat);
		if (size == UINT8_MAX) {
			/* Feature number not listed, ignore it and all higher
			 * numbered ones if the feature data length is known,
			 * otherwise the end of the Extended Header is unknown.
			 */
			if ((flags & BIT(HDT_XH_FEAT_LEN)) == 0U) {
				return LLL_HDT_RX_FMT_ERR;
			}

			break;
		}

		if ((p + size) > end) {
			return LLL_HDT_RX_INVALID;
		}

		switch (feat) {
		case HDT_XH_FEAT_LEN:
			xh_len = p[0];
			break;
		case HDT_XH_FEAT_LQ:
			hdr->has_lq = 1U;
			hdr->lq.rssi = (int8_t)p[0];
			hdr->lq.snr = p[1] & HDT_LQ_SNR_MASK;
			hdr->lq.rate = p[1] >> HDT_LQ_RATE_POS;
			break;
		case HDT_XH_FEAT_CIS_NPI:
			hdr->npi = 1U;
			break;
		case HDT_XH_FEAT_ACL_STOP:
			hdr->stop = 1U;
			break;
		case HDT_XH_FEAT_ACL_NPI:
			hdr->npi = 1U;
			break;
		default:
			break;
		}

		p += size;
	}

	/* Feature data length covers all feature data octets, including any
	 * ignored features.
	 */
	if ((flags & BIT(HDT_XH_FEAT_LEN)) != 0U) {
		if (((data + xh_len) > end) || ((data + xh_len) < p)) {
			return LLL_HDT_RX_INVALID;
		}

		p = data + xh_len;
	}

	*ptr = p;

	return LLL_HDT_RX_VALID;
}

enum lll_hdt_rx_result lll_hdt_rx_pkt_parse(const uint8_t *hpa, const uint8_t *crc_init,
					    uint16_t len_max, bool is_cis,
					    struct lll_hdt_hdr *hdr, uint8_t *payload)
{
	const uint8_t *ch_ptr = &hdt_rx_pkt[LLL_HDT_PKT_RADIO_HDR_SIZE];
	const uint8_t len = hdt_rx_pkt[1];
	enum lll_hdt_rx_result result;
	const uint8_t *hz;
	const uint8_t *end;
	const uint8_t *ptr;
	uint16_t pdu_ctrl;
	uint32_t hec_c;
	uint8_t init;
	uint64_t ch;
	uint32_t crc;
	uint8_t ri;

	if (len < PDU_HDT_CTRL_HDR_SIZE) {
		return LLL_HDT_RX_INVALID;
	}

	ch = sys_get_le64(ch_ptr);

	/* Check HPA-A and HEC-C */
	if ((ch & HDT_CH_HPA_A_MASK) != sys_get_le16(&hpa[3])) {
		return LLL_HDT_RX_INVALID;
	}

	hec_c = (uint32_t)(ch >> HDT_CH_HEC_C_POS) & HDT_CH_HEC_C_MASK;
	if (hec_c != hdt_hec_c_calc(ch, hpa)) {
		return LLL_HDT_RX_INVALID;
	}

	(void)memset(hdr, 0U, sizeof(*hdr));
	hdr->is_cis = is_cis ? 1U : 0U;
	hdr->nesn = (ch >> HDT_CH_NESN_POS) & LLL_HDT_SN_MASK;
	ri = (ch >> HDT_CH_RI_POS) & HDT_CH_RI_MASK;
	pdu_ctrl = (ch >> HDT_CH_PDU_CTRL_POS) & HDT_CH_PDU_CTRL_MASK;

	if (ri == LLL_HDT_RI_SHORT) {
		/* Short format is always valid when received */
		hdr->is_short = 1U;
		hdr->md_cie = ((pdu_ctrl & HDT_PDU_CTRL_MD_CIE) != 0U) ? 1U : 0U;
		hdr->snr = (pdu_ctrl >> HDT_PDU_CTRL_SNR_POS) & HDT_PDU_CTRL_SNR_MASK;

		return LLL_HDT_RX_VALID;
	}

	/* Packet format 1 is not supported */
	if (((ch >> HDT_CH_PFI_POS) & 1U) != 0U) {
		return LLL_HDT_RX_FMT_ERR;
	}

	/* Rate Indicator values reserved for future use */
	if (ri > LLL_HDT_RI_7_5M) {
		return LLL_HDT_RX_INVALID;
	}

	if ((pdu_ctrl < PDU_HDT_INIT_SIZE) ||
	    (len != (PDU_HDT_CTRL_HDR_SIZE + pdu_ctrl + PDU_HDT_CRC_SIZE))) {
		return LLL_HDT_RX_INVALID;
	}

	hz = &ch_ptr[PDU_HDT_CTRL_HDR_SIZE];
	crc = hdt_crc32_calc(crc_init, hz, pdu_ctrl);
	if (crc != sys_get_le32(&hz[pdu_ctrl])) {
		return LLL_HDT_RX_INVALID;
	}

	hdr->ri = ri;

	init = hz[0];
	hdr->sn = (init >> HDT_INIT_SN_POS) & LLL_HDT_SN_MASK;
	hdr->ll_id = init >> HDT_INIT_LLID_POS;
	hdr->md_cie = (init >> HDT_INIT_MD_CIE_POS) & 1U;

	ptr = &hz[PDU_HDT_INIT_SIZE];
	end = &hz[MIN(pdu_ctrl, HDT_HZ_LEN_MAX)];

	if ((init & HDT_INIT_RXPP) != 0U) {
		hdr->has_rx = 1U;

		result = hdt_rx_portion_parse(&ptr, end, hdr);
		if (result != LLL_HDT_RX_VALID) {
			return result;
		}
	}

	if ((init & HDT_INIT_XHP) != 0U) {
		result = hdt_xh_parse(&ptr, end, hdr);
		if (result != LLL_HDT_RX_VALID) {
			return result;
		}
	}

	/* Payload Zone */
	hdr->len = pdu_ctrl - (ptr - hz);

	/* NPI is only used with an empty Payload Zone */
	if ((hdr->npi != 0U) && (hdr->len != 0U)) {
		return LLL_HDT_RX_INVALID;
	}

	/* Discard payload exceeding the receive buffer */
	if (hdr->len > len_max) {
		return LLL_HDT_RX_INVALID;
	}

	(void)memcpy(payload, ptr, hdr->len);

	return LLL_HDT_RX_VALID;
}

enum lll_hdt_rx_result lll_hdt_rx_ack_get(const struct lll_hdt_hdr *hdr, uint8_t win,
					  uint8_t cpn, uint8_t sent, uint8_t *ack_cnt,
					  uint8_t *ack_mask)
{
	uint8_t cnt;
	uint8_t mask;

	/* Peer's ExpectedPayloadNumber derived from NESN shall be between
	 * CurrentPayloadNumber and CurrentPayloadNumber + PayloadWindowSize,
	 * and not beyond the first payload not yet sent.
	 */
	cnt = (hdr->nesn - cpn) & LLL_HDT_SN_MASK;
	if ((cnt > win) || ((sent & BIT_MASK(cnt)) != BIT_MASK(cnt))) {
		return LLL_HDT_RX_FMT_ERR;
	}

	mask = 0U;

	if ((hdr->is_short == 0U) && (hdr->has_rx != 0U)) {
		for (uint8_t k = 0U; k < LLL_HDT_WIN_MAX; k++) {
			const uint8_t idx = cnt + k;

			/* Payloads consist of a single block, block 0 */
			if ((hdr->rx_bitmap[k] & BIT(0)) == 0U) {
				continue;
			}

			/* Acknowledging a payload that is not sent */
			if ((idx >= win) || ((sent & BIT(idx)) == 0U)) {
				return LLL_HDT_RX_FMT_ERR;
			}

			mask |= BIT(idx);
		}
	}

	*ack_cnt = cnt;
	*ack_mask = mask;

	return LLL_HDT_RX_VALID;
}

#if defined(CONFIG_BT_CTLR_CONN_ISO)
void lll_hdt_cis_tx_pkt_set(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			    const struct pdu_cis *pdu_tx)
{
	/* NULL PDU is sent using the short format */
	const struct lll_hdt_hdr hdr = {
		.nesn = cis_lll->hdt.nesn,
		.sn = cis_lll->hdt.sn,
		.ll_id = pdu_tx->ll_id,
		.len = pdu_tx->len,
		.md_cie = pdu_tx->cie,
		.ri = cis_lll->hdt.ri,
		.snr = LLL_HDT_SNR_NONE,
		.is_short = pdu_tx->npi,
		.is_cis = 1U,
	};

	lll_hdt_tx_pkt_build(cis_lll->hdt.hpa, crc_init, &hdr, pdu_tx->payload);

	radio_pkt_configure(RADIO_PKT_CONF_LENGTH_8BIT, UINT8_MAX,
			    RADIO_PKT_CONF_FLAGS(RADIO_PKT_CONF_PDU_TYPE_CIS,
						 PHY_GFSK(LLL_CIS_PHY_TX(cis_lll)),
						 RADIO_PKT_CONF_CTE_DISABLED));

	radio_pkt_tx_set(hdt_tx_pkt);
}

void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll)
{
	radio_pkt_configure(RADIO_PKT_CONF_LENGTH_8BIT, UINT8_MAX,
			    RADIO_PKT_CONF_FLAGS(RADIO_PKT_CONF_PDU_TYPE_CIS,
						 PHY_GFSK(LLL_CIS_PHY_RX(cis_lll)),
						 RADIO_PKT_CONF_CTE_DISABLED));

	radio_pkt_rx_set(lll_hdt_rx_pkt_get());
}

enum lll_hdt_rx_result lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll,
						const uint8_t *crc_init,
						struct pdu_cis *pdu_rx)
{
	enum lll_hdt_rx_result result;
	struct lll_hdt_hdr hdr;
	bool is_null;
	bool is_ack;
	bool is_new;

	result = lll_hdt_rx_pkt_parse(cis_lll->hdt.hpa, crc_init, cis_lll->rx.max_pdu, true,
				      &hdr, pdu_rx->payload);
	if (result != LLL_HDT_RX_VALID) {
		return result;
	}

	/* Payload window size of 1 in packet format 0, the Rx Portion shall
	 * not acknowledge any payload.
	 */
	if ((hdr.has_rx != 0U) && (hdr.rx_map != 0U)) {
		return LLL_HDT_RX_FMT_ERR;
	}

	is_null = (hdr.is_short != 0U) || (hdr.npi != 0U);

	/* Payload window size of 1, NESN acknowledges the current payload
	 * when it equals CurrentPayloadNumber + 1, a payload is new when SN
	 * equals ExpectedPayloadNumber.
	 */
	is_ack = (hdr.nesn == ((cis_lll->hdt.sn + 1U) & LLL_HDT_SN_MASK));
	is_new = (hdr.sn == cis_lll->hdt.nesn);

	/* Represent the acknowledgment using the 1-bit SN and NESN of the
	 * CIS PDU header, so that the CIS ISRs process it unchanged.
	 */
	pdu_rx->nesn = is_ack ? (cis_lll->sn ^ 1U) : cis_lll->sn;
	pdu_rx->sn = is_new ? cis_lll->nesn : (cis_lll->nesn ^ 1U);
	pdu_rx->ll_id = hdr.ll_id;
	pdu_rx->cie = hdr.md_cie;
	pdu_rx->npi = is_null ? 1U : 0U;
	pdu_rx->rfu0 = 0U;
	pdu_rx->rfu1 = 0U;
	pdu_rx->len = hdr.len;

	return LLL_HDT_RX_VALID;
}
#endif /* CONFIG_BT_CTLR_CONN_ISO */
