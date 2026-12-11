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
#include <zephyr/sys/util.h>

#include "util/util.h"
#include "util/mem.h"
#include "util/memq.h"

#include "hal/ccm.h"
#include "hal/radio.h"
#include "hal/radio_hdt.h"

#include "pdu_df.h"
#include "pdu_vendor.h"
#include "pdu.h"

#include "lll.h"
#include "lll_conn_iso.h"
#include "lll_iso_tx.h"

#include "lll_hdt_internal.h"

#include "hal/debug.h"

enum radio_hdt_rx_result lll_hdt_rx_ack_get(const struct radio_hdt_hdr *hdr, uint8_t win,
					    uint8_t cpn, uint8_t sent, uint8_t *ack_cnt,
					    uint8_t *ack_mask)
{
	uint8_t cnt;
	uint8_t mask;

	/* Peer's ExpectedPayloadNumber derived from NESN shall be between
	 * CurrentPayloadNumber and CurrentPayloadNumber + PayloadWindowSize,
	 * and not beyond the first payload not yet sent.
	 */
	cnt = (hdr->nesn - cpn) & RADIO_HDT_SN_MASK;
	if ((cnt > win) || ((sent & BIT_MASK(cnt)) != BIT_MASK(cnt))) {
		return RADIO_HDT_RX_FMT_ERR;
	}

	mask = 0U;

	if ((hdr->is_short == 0U) && (hdr->has_rx != 0U)) {
		for (uint8_t k = 0U; k < RADIO_HDT_WIN_MAX; k++) {
			const uint8_t idx = cnt + k;

			/* Payloads consist of a single block, block 0 */
			if ((hdr->rx_bitmap[k] & BIT(0)) == 0U) {
				continue;
			}

			/* Acknowledging a payload that is not sent */
			if ((idx >= win) || ((sent & BIT(idx)) == 0U)) {
				return RADIO_HDT_RX_FMT_ERR;
			}

			mask |= BIT(idx);
		}
	}

	*ack_cnt = cnt;
	*ack_mask = mask;

	return RADIO_HDT_RX_VALID;
}

#if defined(CONFIG_BT_CTLR_CONN_ISO)
/* Packet received on a CIS, payloads used by lll_hdt_cis_rx_extra_get() */
static struct radio_hdt_hdr hdt_cis_rx_hdr;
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
					struct radio_hdt_hdr *hdr)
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
		if (radio_hdt_pf1_pkt_len_get(cnt + 1U, pz_len_new) > len_max) {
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
	struct radio_hdt_hdr hdr = {
		.cnt = 1U,
		.nesn = cis_lll->hdt.nesn,
		.sn = cis_lll->hdt.sn,
		.ll_id = pdu_tx->ll_id,
		.len = pdu_tx->len,
		.md_cie = pdu_tx->cie,
		.ri = cis_lll->hdt.ri,
		.snr = RADIO_HDT_SNR_NONE,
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

	radio_hdt_pkt_configure(RADIO_PKT_CONF_PDU_TYPE_CIS, LLL_CIS_PHY_TX(cis_lll));
	radio_hdt_tx_pkt_set(cis_lll->hdt.hpa, crc_init, &hdr, pdu_tx->payload);
}

void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll)
{
	radio_hdt_pkt_configure(RADIO_PKT_CONF_PDU_TYPE_CIS, LLL_CIS_PHY_RX(cis_lll));
	radio_hdt_rx_pkt_set();
}

enum radio_hdt_rx_result lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll,
						  const uint8_t *crc_init,
						  struct pdu_cis *pdu_rx)
{
	struct radio_hdt_hdr *hdr = &hdt_cis_rx_hdr;
	enum radio_hdt_rx_result result;
	uint8_t ack_cnt;
	bool is_null;
	bool is_new;
	uint8_t n;

	hdt_cis_rx_extra = 0U;
	hdt_cis_ack_extra = 0U;

	result = radio_hdt_rx_pkt_parse(cis_lll->hdt.hpa, crc_init, cis_lll->rx.max_pdu, true,
					hdr, pdu_rx->payload);
	if (result != RADIO_HDT_RX_VALID) {
		return result;
	}

	/* Payloads per packet format 1 packet within the Payload Window Size */
	if ((hdr->pf1 != 0U) && (hdr->cnt > cis_lll->hdt.win_rx)) {
		return RADIO_HDT_RX_FMT_ERR;
	}

	/* Acknowledgment is cumulative using NESN, the Rx Portion shall not
	 * acknowledge any payload.
	 */
	if ((hdr->has_rx != 0U) && (hdr->rx_map != 0U)) {
		return RADIO_HDT_RX_FMT_ERR;
	}

	is_null = (hdr->is_short != 0U) || (hdr->npi != 0U);

	/* NESN acknowledges payloads CurrentPayloadNumber to NESN - 1, an
	 * NESN beyond the Payload Window Size acknowledges no payload.
	 */
	ack_cnt = (hdr->nesn - cis_lll->hdt.sn) & RADIO_HDT_SN_MASK;
	if (ack_cnt > cis_lll->hdt.win_tx) {
		ack_cnt = 0U;
	}

	/* Payload ExpectedPayloadNumber and the consecutive valid payloads
	 * that follow it are new.
	 */
	hdt_cis_rx_k = (cis_lll->hdt.nesn - hdr->sn) & RADIO_HDT_SN_MASK;
	n = 0U;
	if (!is_null) {
		while (((hdt_cis_rx_k + n) < hdr->cnt) && (hdr->pl[hdt_cis_rx_k + n].valid != 0U)) {
			n++;
		}
	}
	is_new = (n != 0U);

	if (is_new && (hdr->pf1 != 0U)) {
		const struct radio_hdt_pl *pl = &hdr->pl[hdt_cis_rx_k];

		radio_hdt_rx_payload_copy(hdr, hdt_cis_rx_k, pdu_rx->payload);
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

	return RADIO_HDT_RX_VALID;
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
	const struct radio_hdt_pl *pl = &hdt_cis_rx_hdr.pl[k];

	radio_hdt_rx_payload_copy(&hdt_cis_rx_hdr, k, pdu_rx->payload);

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
