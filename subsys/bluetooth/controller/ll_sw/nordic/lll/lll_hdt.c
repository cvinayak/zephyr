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
#define HDT_CH_RI_POS          20U
#define HDT_CH_RI_MASK         BIT_MASK(3U)
#define HDT_CH_PDU_CTRL_POS    24U
#define HDT_CH_PDU_CTRL_MASK   BIT_MASK(9U)
#define HDT_CH_HEC_C_POS       33U
#define HDT_CH_HEC_C_MASK      BIT_MASK(24U)

#define HDT_RI_SHORT           0U
#define HDT_RI_2M              1U

/* PDU Control field MD/CIE bit in the short format */
#define HDT_PDU_CTRL_MD_CIE    BIT(0)

/* Initial Portion fields for ACL and CIS packets in packet format 0 */
#define HDT_INIT_XHP           BIT(0)
#define HDT_INIT_RXPP          BIT(1)
#define HDT_INIT_MD_CIE_POS    2U
#define HDT_INIT_SN_POS        3U
#define HDT_INIT_LLID_POS      6U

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
	ch |= (uint64_t)(hdr->nesn & LLL_HDT_SN_MASK) << HDT_CH_NESN_POS;

	if (hdr->is_short != 0U) {
		/* Short format, no PDU Header Zone or Payload Zone */
		ch |= (uint64_t)HDT_RI_SHORT << HDT_CH_RI_POS;
		if (hdr->md_cie != 0U) {
			ch |= (uint64_t)HDT_PDU_CTRL_MD_CIE << HDT_CH_PDU_CTRL_POS;
		}

		len = PDU_HDT_CTRL_HDR_SIZE;
	} else {
		uint8_t *init_ptr = &ch_ptr[PDU_HDT_CTRL_HDR_SIZE];
		uint16_t hz_pz_len;
		uint32_t crc;

		LL_ASSERT_DBG(hdr->len <= PDU_HDT_EMU_PAYLOAD_SIZE_MAX);

		/* Packet format 0, PDU Control is the length of the PDU Header
		 * Zone and Payload Zone.
		 */
		hz_pz_len = PDU_HDT_INIT_SIZE + hdr->len;
		ch |= (uint64_t)HDT_RI_2M << HDT_CH_RI_POS;
		ch |= (uint64_t)hz_pz_len << HDT_CH_PDU_CTRL_POS;

		init_ptr[0] = (hdr->md_cie << HDT_INIT_MD_CIE_POS) |
			      ((hdr->sn & LLL_HDT_SN_MASK) << HDT_INIT_SN_POS) |
			      (hdr->ll_id << HDT_INIT_LLID_POS);
		(void)memcpy(&init_ptr[PDU_HDT_INIT_SIZE], payload, hdr->len);

		crc = hdt_crc32_calc(crc_init, init_ptr, hz_pz_len);
		sys_put_le32(crc, &init_ptr[hz_pz_len]);

		len = PDU_HDT_OVERHEAD_SIZE + hdr->len;
	}

	ch |= (uint64_t)hdt_hec_c_calc(ch, hpa) << HDT_CH_HEC_C_POS;
	sys_put_le64(ch, ch_ptr);

	hdt_tx_pkt[0] = 0U;
	hdt_tx_pkt[1] = len;
	hdt_tx_pkt[2] = 0U;
}

bool lll_hdt_rx_pkt_parse(const uint8_t *hpa, const uint8_t *crc_init,
			  uint16_t len_max, struct lll_hdt_hdr *hdr,
			  uint8_t *payload)
{
	const uint8_t *ch_ptr = &hdt_rx_pkt[LLL_HDT_PKT_RADIO_HDR_SIZE];
	const uint8_t len = hdt_rx_pkt[1];
	const uint8_t *init_ptr;
	uint16_t pdu_ctrl;
	uint32_t hec_c;
	uint8_t init;
	uint64_t ch;
	uint32_t crc;
	uint8_t ri;

	if (len < PDU_HDT_CTRL_HDR_SIZE) {
		return false;
	}

	ch = sys_get_le64(ch_ptr);

	/* Check HPA-A and HEC-C */
	if ((ch & HDT_CH_HPA_A_MASK) != sys_get_le16(&hpa[3])) {
		return false;
	}

	hec_c = (uint32_t)(ch >> HDT_CH_HEC_C_POS) & HDT_CH_HEC_C_MASK;
	if (hec_c != hdt_hec_c_calc(ch, hpa)) {
		return false;
	}

	hdr->nesn = (ch >> HDT_CH_NESN_POS) & LLL_HDT_SN_MASK;
	ri = (ch >> HDT_CH_RI_POS) & HDT_CH_RI_MASK;
	pdu_ctrl = (ch >> HDT_CH_PDU_CTRL_POS) & HDT_CH_PDU_CTRL_MASK;

	if (ri == HDT_RI_SHORT) {
		/* Short format is always valid when received */
		hdr->is_short = 1U;
		hdr->md_cie = ((pdu_ctrl & HDT_PDU_CTRL_MD_CIE) != 0U) ? 1U : 0U;
		hdr->sn = 0U;
		hdr->ll_id = 0U;
		hdr->len = 0U;

		return true;
	}

	/* Only packet format 0 with an Initial Portion is supported */
	if ((ri != HDT_RI_2M) || (pdu_ctrl < PDU_HDT_INIT_SIZE) ||
	    (len != (PDU_HDT_CTRL_HDR_SIZE + pdu_ctrl + PDU_HDT_CRC_SIZE))) {
		return false;
	}

	init_ptr = &ch_ptr[PDU_HDT_CTRL_HDR_SIZE];
	crc = hdt_crc32_calc(crc_init, init_ptr, pdu_ctrl);
	if (crc != sys_get_le32(&init_ptr[pdu_ctrl])) {
		return false;
	}

	/* Rx Portion, Tx Portion and Extended Header not supported */
	init = init_ptr[0];
	if ((init & (HDT_INIT_XHP | HDT_INIT_RXPP)) != 0U) {
		return false;
	}

	/* Discard payload exceeding the receive buffer */
	if ((pdu_ctrl - PDU_HDT_INIT_SIZE) > len_max) {
		return false;
	}

	hdr->is_short = 0U;
	hdr->sn = (init >> HDT_INIT_SN_POS) & LLL_HDT_SN_MASK;
	hdr->ll_id = init >> HDT_INIT_LLID_POS;
	hdr->md_cie = (init >> HDT_INIT_MD_CIE_POS) & 1U;
	hdr->len = pdu_ctrl - PDU_HDT_INIT_SIZE;
	(void)memcpy(payload, &init_ptr[PDU_HDT_INIT_SIZE], hdr->len);

	return true;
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
		.is_short = pdu_tx->npi,
	};

	lll_hdt_tx_pkt_build(cis_lll->hdt.hpa, crc_init, &hdr, pdu_tx->payload);

	radio_pkt_configure(RADIO_PKT_CONF_LENGTH_8BIT, UINT8_MAX,
			    RADIO_PKT_CONF_FLAGS(RADIO_PKT_CONF_PDU_TYPE_CIS,
						 PHY_GFSK(cis_lll->tx.phy),
						 RADIO_PKT_CONF_CTE_DISABLED));

	radio_pkt_tx_set(hdt_tx_pkt);
}

void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll)
{
	radio_pkt_configure(RADIO_PKT_CONF_LENGTH_8BIT, UINT8_MAX,
			    RADIO_PKT_CONF_FLAGS(RADIO_PKT_CONF_PDU_TYPE_CIS,
						 PHY_GFSK(cis_lll->rx.phy),
						 RADIO_PKT_CONF_CTE_DISABLED));

	radio_pkt_rx_set(lll_hdt_rx_pkt_get());
}

bool lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			      struct pdu_cis *pdu_rx)
{
	struct lll_hdt_hdr hdr;
	bool is_ack;
	bool is_new;

	if (!lll_hdt_rx_pkt_parse(cis_lll->hdt.hpa, crc_init, cis_lll->rx.max_pdu, &hdr,
				  pdu_rx->payload)) {
		return false;
	}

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
	pdu_rx->npi = hdr.is_short;
	pdu_rx->rfu0 = 0U;
	pdu_rx->rfu1 = 0U;
	pdu_rx->len = hdr.len;

	return true;
}
#endif /* CONFIG_BT_CTLR_CONN_ISO */
