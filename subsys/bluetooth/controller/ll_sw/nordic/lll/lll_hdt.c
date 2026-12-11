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
#include "lll_iso_tx.h"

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

/* Initial Portion Tx Portion Present field in packet format 1 */
#define HDT_INIT_TXPP          BIT(6)

/* PDU Header Zone maximum length, excluding HEC-P */
#define HDT_HZ_LEN_MAX         63U

/* Packet format 1 PDU Control field, the PDU Header Zone length excluding
 * HEC-P and the PHY INT field.
 */
#define HDT_PF1_HZ_LEN_MASK    BIT_MASK(6U)
#define HDT_PF1_PHY_INT        (BIT_MASK(2U) << 6)

/* Packet format 1 HEC-P size, and the size a Payload Zone of 1 to 15 octets
 * is padded to.
 */
#define HDT_HEC_P_SIZE         3U
#define HDT_PZ_PAD_SIZE        16U

/* Tx Portion DscType values, Core v7.0 Vol 6, Part B, Table 2.55 */
#define HDT_DSC_NONE           0U
#define HDT_DSC_SINGLE         1U
#define HDT_DSC_BITMAP8        2U
#define HDT_DSC_BITMAP16       3U
#define HDT_DSC_GET(map, k)    (((map) >> ((k) << 1)) & BIT_MASK(2U))

/* LL Descriptor fields */
#define HDT_DSC_PL_MASK        BIT_MASK(13U)
#define HDT_DSC_LLID_POS       13U
#define HDT_DSC_NB_MASK        BIT_MASK(4U)
#define HDT_DSC_BS_POS         4U
#define HDT_DSC_BS_MASK        BIT_MASK(9U)
#define HDT_DSC_SINGLE_SIZE    2U
#define HDT_DSC_BLOCKS_SIZE    2U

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

static uint32_t hdt_hec_preset(const uint8_t *hpa)
{
	/* Shift register position b preset with bit b of the HPA. The
	 * register is kept bit reversed so that it shifts right and its
	 * least significant bit (position 23) is transmitted first.
	 */
	return hdt_bit_reverse(sys_get_le24(hpa), 24U);
}

static uint32_t hdt_hec_update(uint32_t state, uint64_t bits, uint8_t count)
{
	for (uint8_t i = 0U; i < count; i++) {
		const bool feedback = ((state ^ (uint32_t)(bits >> i)) & 1U) != 0U;

		state >>= 1;
		if (feedback) {
			state ^= HDT_HEC_C_POLY_REFLECTED;
		}
	}

	return state;
}

static uint32_t hdt_hec_c_calc(uint64_t ch, const uint8_t *hpa)
{
	return hdt_hec_update(hdt_hec_preset(hpa), ch, HDT_CH_HEC_C_POS);
}

static uint32_t hdt_hec_p_calc(const uint8_t *hpa, const uint8_t *hz, uint8_t hz_len)
{
	uint32_t state;

	/* HEC-P uses the HEC-C polynomial and preset, over the PDU Header Zone
	 * octets other than HEC-P, least significant bit first.
	 */
	state = hdt_hec_preset(hpa);
	for (uint8_t i = 0U; i < hz_len; i++) {
		state = hdt_hec_update(state, hz[i], 8U);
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

	init = (hdr->md_cie << HDT_INIT_MD_CIE_POS) | (hdr->sn << HDT_INIT_SN_POS);
	if (hdr->pf1 == 0U) {
		init |= hdr->ll_id << HDT_INIT_LLID_POS;
	}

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

	/* Tx Portion, packet format 1 payloads P+0 to P+cnt-1 consist of a
	 * single block each.
	 */
	if (hdr->pf1 != 0U) {
		uint8_t *map_ptr = ptr++;

		init |= HDT_INIT_TXPP;

		*map_ptr = 0U;
		for (uint8_t k = 0U; k < hdr->cnt; k++) {
			const struct lll_hdt_pl *pl = &hdr->pl[k];

			*map_ptr |= HDT_DSC_SINGLE << (k << 1);
			sys_put_le16((pl->len & HDT_DSC_PL_MASK) | (pl->ll_id << HDT_DSC_LLID_POS),
				     ptr);
			ptr += HDT_DSC_SINGLE_SIZE;
		}
	}

	/* Extended Header, the feature data length feature is included in all
	 * packets that contain an Extended Header.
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

uint16_t lll_hdt_pf1_pkt_len_get(uint8_t cnt, uint16_t pz_len)
{
	/* Packet format 1 with the Tx Portion and no Rx Portion or Extended
	 * Header, pz_len includes the block CRC-32s.
	 */
	if ((pz_len != 0U) && (pz_len < HDT_PZ_PAD_SIZE)) {
		pz_len = HDT_PZ_PAD_SIZE;
	}

	return PDU_HDT_CTRL_HDR_SIZE + PDU_HDT_INIT_SIZE + sizeof(uint8_t) +
	       (cnt * HDT_DSC_SINGLE_SIZE) + HDT_HEC_P_SIZE + pz_len;
}

static uint8_t hdt_pf1_build(uint8_t *hz, const uint8_t *hpa, const uint8_t *crc_init,
			     const struct lll_hdt_hdr *hdr, uint16_t *pdu_ctrl)
{
	uint16_t pz_len;
	uint8_t hz_len;
	uint8_t *pz;
	uint8_t *ptr;

	hz_len = hdt_hz_build(hz, hdr);
	LL_ASSERT_DBG(hz_len <= HDT_HZ_LEN_MAX);

	sys_put_le24(hdt_hec_p_calc(hpa, hz, hz_len), &hz[hz_len]);

	/* Payload Zone, each block followed by its CRC-32, an Empty Payload
	 * has no block.
	 */
	pz = &hz[hz_len + HDT_HEC_P_SIZE];
	ptr = pz;
	for (uint8_t k = 0U; k < hdr->cnt; k++) {
		const struct lll_hdt_pl *pl = &hdr->pl[k];

		if (pl->len == 0U) {
			continue;
		}

		(void)memcpy(ptr, pl->data, pl->len);
		sys_put_le32(hdt_crc32_calc(crc_init, ptr, pl->len), &ptr[pl->len]);
		ptr += pl->len + PDU_HDT_CRC_SIZE;
	}

	pz_len = ptr - pz;
	if ((pz_len != 0U) && (pz_len < HDT_PZ_PAD_SIZE)) {
		(void)memset(ptr, 0U, HDT_PZ_PAD_SIZE - pz_len);
		pz_len = HDT_PZ_PAD_SIZE;
	}

	*pdu_ctrl = hz_len | HDT_PF1_PHY_INT;

	LL_ASSERT_DBG((PDU_HDT_CTRL_HDR_SIZE + hz_len + HDT_HEC_P_SIZE + pz_len) <= UINT8_MAX);

	return PDU_HDT_CTRL_HDR_SIZE + hz_len + HDT_HEC_P_SIZE + pz_len;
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
	} else if (hdr->pf1 != 0U) {
		uint16_t pdu_ctrl;
		uint8_t ri;

		len = hdt_pf1_build(&ch_ptr[PDU_HDT_CTRL_HDR_SIZE], hpa, crc_init, hdr,
				    &pdu_ctrl);

		ri = (hdr->ri != LLL_HDT_RI_SHORT) ? hdr->ri : LLL_HDT_RI_2M;
		ch |= (uint64_t)ri << HDT_CH_RI_POS;
		ch |= BIT64(HDT_CH_PFI_POS);
		ch |= (uint64_t)pdu_ctrl << HDT_CH_PDU_CTRL_POS;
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
	if (OCTET3_LEN != 0U) {
		hdt_tx_pkt[2] = 0U;
	}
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

static enum lll_hdt_rx_result hdt_tx_portion_parse(const uint8_t **ptr, const uint8_t *end,
						   struct lll_hdt_hdr *hdr)
{
	const uint8_t *p = *ptr;

	if (p >= end) {
		return LLL_HDT_RX_INVALID;
	}

	hdr->tx_map = *p++;

	for (uint8_t k = 0U; k < LLL_HDT_WIN_MAX; k++) {
		const uint8_t dsc = HDT_DSC_GET(hdr->tx_map, k);
		struct lll_hdt_pl *pl = &hdr->pl[k];
		uint16_t value;

		if (dsc == HDT_DSC_NONE) {
			continue;
		}

		if ((p + HDT_DSC_SINGLE_SIZE) > end) {
			return LLL_HDT_RX_INVALID;
		}

		value = sys_get_le16(p);
		p += HDT_DSC_SINGLE_SIZE;

		pl->len = value & HDT_DSC_PL_MASK;
		pl->ll_id = (value >> HDT_DSC_LLID_POS) & BIT_MASK(2U);

		if (dsc == HDT_DSC_SINGLE) {
			pl->nb = 0U;
			pl->block_size = 0U;
			pl->block_map = BIT(0);
		} else {
			const uint8_t map_size = (dsc == HDT_DSC_BITMAP8) ? sizeof(uint8_t) :
									      sizeof(uint16_t);

			if ((p + HDT_DSC_BLOCKS_SIZE + map_size) > end) {
				return LLL_HDT_RX_INVALID;
			}

			value = sys_get_le16(p);
			p += HDT_DSC_BLOCKS_SIZE;

			pl->nb = value & HDT_DSC_NB_MASK;
			pl->block_size = (value >> HDT_DSC_BS_POS) & HDT_DSC_BS_MASK;
			pl->block_map = (map_size == sizeof(uint8_t)) ? p[0] : sys_get_le16(p);
			p += map_size;

			/* Nb shall not be zero with DscType 0b10 or 0b11 */
			if (pl->nb == 0U) {
				return LLL_HDT_RX_FMT_ERR;
			}

			/* Last block length is the Payload Length less the
			 * length of blocks 0 to Nb - 1.
			 */
			if (((uint32_t)pl->nb * pl->block_size) > pl->len) {
				return LLL_HDT_RX_INVALID;
			}

			pl->block_map &= BIT_MASK(pl->nb + 1U);
		}

		hdr->cnt = k + 1U;
	}

	*ptr = p;

	return LLL_HDT_RX_VALID;
}

static enum lll_hdt_rx_result hdt_pz_parse(const uint8_t *crc_init, uint16_t len_max,
					   const uint8_t *pz, const uint8_t *end,
					   struct lll_hdt_hdr *hdr)
{
	const uint8_t *p = pz;

	/* Blocks in the order of payload, then block, each followed by its
	 * CRC-32. A payload is processed when all its blocks are received
	 * with a valid CRC-32.
	 */
	for (uint8_t k = 0U; k < hdr->cnt; k++) {
		struct lll_hdt_pl *pl = &hdr->pl[k];
		uint16_t rem;
		bool valid;

		if (HDT_DSC_GET(hdr->tx_map, k) == HDT_DSC_NONE) {
			continue;
		}

		valid = (pl->len <= len_max) && (pl->block_map == BIT_MASK(pl->nb + 1U));
		pl->data = p;
		rem = pl->len;

		for (uint8_t b = 0U; (b <= pl->nb) && (rem != 0U); b++) {
			const uint16_t block_len = (b < pl->nb) ? pl->block_size : rem;

			rem -= block_len;

			if ((pl->block_map & BIT(b)) == 0U) {
				continue;
			}

			if ((p + block_len + PDU_HDT_CRC_SIZE) > end) {
				return LLL_HDT_RX_INVALID;
			}

			if (hdt_crc32_calc(crc_init, p, block_len) !=
			    sys_get_le32(&p[block_len])) {
				valid = false;
			}

			p += block_len + PDU_HDT_CRC_SIZE;
		}

		pl->valid = valid ? 1U : 0U;
	}

	return LLL_HDT_RX_VALID;
}

static enum lll_hdt_rx_result hdt_pf1_parse(const uint8_t *hpa, const uint8_t *crc_init,
					    uint16_t len_max, uint16_t pdu_ctrl,
					    const uint8_t *hz, const uint8_t *end,
					    struct lll_hdt_hdr *hdr)
{
	const uint8_t hz_len = pdu_ctrl & HDT_PF1_HZ_LEN_MASK;
	enum lll_hdt_rx_result result;
	const uint8_t *hz_end;
	const uint8_t *ptr;
	uint8_t init;

	/* HEC-P valid means the packet is valid, blocks are then checked
	 * using their CRC-32.
	 */
	if ((hz_len < PDU_HDT_INIT_SIZE) || ((hz + hz_len + HDT_HEC_P_SIZE) > end)) {
		return LLL_HDT_RX_INVALID;
	}

	if (sys_get_le24(&hz[hz_len]) != hdt_hec_p_calc(hpa, hz, hz_len)) {
		return LLL_HDT_RX_INVALID;
	}

	hdr->pf1 = 1U;

	init = hz[0];
	hdr->sn = (init >> HDT_INIT_SN_POS) & LLL_HDT_SN_MASK;
	hdr->md_cie = (init >> HDT_INIT_MD_CIE_POS) & 1U;

	/* At least one of the Rx Portion, Tx Portion and Extended Header */
	if ((init & (HDT_INIT_XHP | HDT_INIT_RXPP | HDT_INIT_TXPP)) == 0U) {
		return LLL_HDT_RX_FMT_ERR;
	}

	ptr = &hz[PDU_HDT_INIT_SIZE];
	hz_end = &hz[hz_len];

	if ((init & HDT_INIT_RXPP) != 0U) {
		hdr->has_rx = 1U;

		result = hdt_rx_portion_parse(&ptr, hz_end, hdr);
		if (result != LLL_HDT_RX_VALID) {
			return result;
		}
	}

	if ((init & HDT_INIT_TXPP) != 0U) {
		result = hdt_tx_portion_parse(&ptr, hz_end, hdr);
		if (result != LLL_HDT_RX_VALID) {
			return result;
		}
	}

	if ((init & HDT_INIT_XHP) != 0U) {
		result = hdt_xh_parse(&ptr, hz_end, hdr);
		if (result != LLL_HDT_RX_VALID) {
			return result;
		}
	}

	return hdt_pz_parse(crc_init, len_max, &hz[hz_len + HDT_HEC_P_SIZE], end, hdr);
}

void lll_hdt_rx_payload_copy(const struct lll_hdt_hdr *hdr, uint8_t k, uint8_t *dst)
{
	const struct lll_hdt_pl *pl = &hdr->pl[k];
	const uint8_t *src = pl->data;
	uint16_t rem = pl->len;

	/* Reassemble the blocks of a valid payload, skipping their CRC-32 */
	for (uint8_t b = 0U; (b <= pl->nb) && (rem != 0U); b++) {
		const uint16_t block_len = (b < pl->nb) ? pl->block_size : rem;

		(void)memcpy(dst, src, block_len);
		dst += block_len;
		src += block_len + PDU_HDT_CRC_SIZE;
		rem -= block_len;
	}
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

	/* Rate Indicator values reserved for future use */
	if (ri > LLL_HDT_RI_7_5M) {
		return LLL_HDT_RX_INVALID;
	}

	hdr->ri = ri;

	if (((ch >> HDT_CH_PFI_POS) & 1U) != 0U) {
		return hdt_pf1_parse(hpa, crc_init, len_max, pdu_ctrl,
				     &ch_ptr[PDU_HDT_CTRL_HDR_SIZE], &ch_ptr[len], hdr);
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

	/* Payload P+0, a Null PDU has no payload */
	if (hdr->npi == 0U) {
		hdr->cnt = 1U;
		hdr->tx_map = HDT_DSC_SINGLE;
		hdr->pl[0].data = ptr;
		hdr->pl[0].len = hdr->len;
		hdr->pl[0].ll_id = hdr->ll_id;
		hdr->pl[0].block_map = BIT(0);
		hdr->pl[0].valid = 1U;
	}

	if (payload != NULL) {
		(void)memcpy(payload, ptr, hdr->len);
	}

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
/* Packet received on a CIS, payloads used by lll_hdt_cis_rx_extra_get() */
static struct lll_hdt_hdr hdt_cis_rx_hdr;
/* Index in hdt_cis_rx_hdr of the payload ExpectedPayloadNumber */
static uint8_t hdt_cis_rx_k;
/* Consecutive new valid payloads after payload ExpectedPayloadNumber */
static uint8_t hdt_cis_rx_extra;
/* Payloads acknowledged after payload CurrentPayloadNumber */
static uint8_t hdt_cis_ack_extra;

/* Payloads CurrentPayloadNumber + 1 onwards of the current CIS event, one
 * block each, while the packet format 1 packet is not longer than the packet
 * format 0 packet with Max_PDU octets, so that the subevent timing is
 * unchanged.
 */
static uint8_t hdt_cis_pf1_tx_units_get(struct lll_conn_iso_stream *cis_lll,
					struct lll_hdt_hdr *hdr)
{
	const uint16_t len_max = PDU_HDT_CTRL_HDR_SIZE + PDU_HDT_INIT_SIZE +
				 cis_lll->tx.max_pdu + PDU_HDT_CRC_SIZE;
	const uint8_t rem = cis_lll->tx.bn - cis_lll->tx.bn_curr;
	uint64_t payload_count;
	memq_link_t *link;
	uint16_t pz_len;
	uint8_t cnt;

	payload_count = cis_lll->tx.payload_count + cis_lll->tx.bn_curr;
	pz_len = (hdr->pl[0].len != 0U) ? (hdr->pl[0].len + PDU_HDT_CRC_SIZE) : 0U;
	cnt = 1U;

	link = cis_lll->memq_tx.head;
	while ((cnt < cis_lll->hdt.win_tx) && (cnt <= rem) && (link != cis_lll->memq_tx.tail)) {
		struct node_tx_iso *node_tx = link->mem;
		struct pdu_cis *pdu;
		uint16_t pz_len_new;
		uint16_t len;

		link = link->next;

		if (node_tx->payload_count < payload_count) {
			continue;
		}

		if (node_tx->payload_count != payload_count) {
			break;
		}

		pdu = (void *)node_tx->pdu;
		len = pdu->len;
		pz_len_new = pz_len + ((len != 0U) ? (len + PDU_HDT_CRC_SIZE) : 0U);
		if (lll_hdt_pf1_pkt_len_get(cnt + 1U, pz_len_new) > len_max) {
			break;
		}

		hdr->pl[cnt].data = pdu->payload;
		hdr->pl[cnt].len = len;
		hdr->pl[cnt].ll_id = pdu->ll_id;

		pz_len = pz_len_new;
		payload_count++;
		cnt++;
	}

	return cnt;
}

void lll_hdt_cis_tx_pkt_set(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			    const struct pdu_cis *pdu_tx)
{
	/* NULL PDU is sent using the short format */
	struct lll_hdt_hdr hdr = {
		.cnt = 1U,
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

	if ((pdu_tx->npi == 0U) && (cis_lll->hdt.win_tx > 1U)) {
		/* Packet format 1 with payloads CurrentPayloadNumber onwards */
		hdr.pl[0].data = pdu_tx->payload;
		hdr.pl[0].len = pdu_tx->len;
		hdr.pl[0].ll_id = pdu_tx->ll_id;

		hdr.cnt = hdt_cis_pf1_tx_units_get(cis_lll, &hdr);
		if (hdr.cnt > 1U) {
			hdr.pf1 = 1U;
		}
	}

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
	struct lll_hdt_hdr *hdr = &hdt_cis_rx_hdr;
	enum lll_hdt_rx_result result;
	uint8_t ack_cnt;
	bool is_null;
	bool is_new;
	uint8_t n;

	hdt_cis_rx_extra = 0U;
	hdt_cis_ack_extra = 0U;

	result = lll_hdt_rx_pkt_parse(cis_lll->hdt.hpa, crc_init, cis_lll->rx.max_pdu, true,
				      hdr, pdu_rx->payload);
	if (result != LLL_HDT_RX_VALID) {
		return result;
	}

	/* Payloads per packet format 1 packet within the Payload Window Size */
	if ((hdr->pf1 != 0U) && (hdr->cnt > cis_lll->hdt.win_rx)) {
		return LLL_HDT_RX_FMT_ERR;
	}

	/* Acknowledgment is cumulative using NESN, the Rx Portion shall not
	 * acknowledge any payload.
	 */
	if ((hdr->has_rx != 0U) && (hdr->rx_map != 0U)) {
		return LLL_HDT_RX_FMT_ERR;
	}

	is_null = (hdr->is_short != 0U) || (hdr->npi != 0U);

	/* NESN acknowledges payloads CurrentPayloadNumber to NESN - 1, an
	 * NESN beyond the Payload Window Size acknowledges no payload.
	 */
	ack_cnt = (hdr->nesn - cis_lll->hdt.sn) & LLL_HDT_SN_MASK;
	if (ack_cnt > cis_lll->hdt.win_tx) {
		ack_cnt = 0U;
	}

	/* Payload ExpectedPayloadNumber and the consecutive valid payloads
	 * that follow it are new.
	 */
	hdt_cis_rx_k = (cis_lll->hdt.nesn - hdr->sn) & LLL_HDT_SN_MASK;
	n = 0U;
	if (!is_null) {
		while (((hdt_cis_rx_k + n) < hdr->cnt) && (hdr->pl[hdt_cis_rx_k + n].valid != 0U)) {
			n++;
		}
	}
	is_new = (n != 0U);

	if (is_new && (hdr->pf1 != 0U)) {
		const struct lll_hdt_pl *pl = &hdr->pl[hdt_cis_rx_k];

		lll_hdt_rx_payload_copy(hdr, hdt_cis_rx_k, pdu_rx->payload);
		hdr->len = pl->len;
		hdr->ll_id = pl->ll_id;
	}

	hdt_cis_rx_extra = is_new ? (n - 1U) : 0U;
	hdt_cis_ack_extra = (ack_cnt > 1U) ? (ack_cnt - 1U) : 0U;

	/* Represent the first acknowledgment and the first new payload using
	 * the 1-bit SN and NESN of the CIS PDU header, so that the CIS ISRs
	 * process it unchanged.
	 */
	pdu_rx->nesn = (ack_cnt != 0U) ? (cis_lll->sn ^ 1U) : cis_lll->sn;
	pdu_rx->sn = is_new ? cis_lll->nesn : (cis_lll->nesn ^ 1U);
	pdu_rx->ll_id = hdr->ll_id;
	pdu_rx->cie = hdr->md_cie;
	pdu_rx->npi = is_null ? 1U : 0U;
	pdu_rx->rfu0 = 0U;
	pdu_rx->rfu1 = 0U;
	pdu_rx->len = is_null ? 0U : hdr->len;

	return LLL_HDT_RX_VALID;
}

uint8_t lll_hdt_cis_ack_extra_get(void)
{
	return hdt_cis_ack_extra;
}

uint8_t lll_hdt_cis_rx_extra_get(void)
{
	return hdt_cis_rx_extra;
}

void lll_hdt_cis_rx_extra_copy(uint8_t i, struct pdu_cis *pdu_rx)
{
	const uint8_t k = hdt_cis_rx_k + i;
	const struct lll_hdt_pl *pl = &hdt_cis_rx_hdr.pl[k];

	lll_hdt_rx_payload_copy(&hdt_cis_rx_hdr, k, pdu_rx->payload);

	pdu_rx->ll_id = pl->ll_id;
	pdu_rx->nesn = 0U;
	pdu_rx->sn = 0U;
	pdu_rx->cie = hdt_cis_rx_hdr.md_cie;
	pdu_rx->npi = 0U;
	pdu_rx->rfu0 = 0U;
	pdu_rx->rfu1 = 0U;
	pdu_rx->len = pl->len;
}
#endif /* CONFIG_BT_CTLR_CONN_ISO */
