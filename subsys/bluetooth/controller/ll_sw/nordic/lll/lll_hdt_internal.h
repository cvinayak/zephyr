/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* LE HDT PHY packets are emulated using the LE 2M PHY radio mode. The radio
 * packet buffer has the nRF S0, LENGTH and S1 placeholder octets, followed by
 * the Control Header, the Initial Portion, the payload and the CRC-32.
 */
#define LLL_HDT_PKT_RADIO_HDR_SIZE 3U
#define LLL_HDT_PKT_SIZE_MAX       (LLL_HDT_PKT_RADIO_HDR_SIZE + UINT8_MAX)

/* Control Header NESN and Initial Portion SN fields are 3 bits */
#define LLL_HDT_SN_MASK            BIT_MASK(3U)

/* Fields of a packet that are not part of the payload */
struct lll_hdt_hdr {
	uint8_t nesn;     /* NESN in the Control Header */
	uint8_t sn;       /* SN in the Initial Portion */
	uint8_t ll_id;    /* LLID in the Initial Portion */
	uint8_t len;      /* Payload length */
	uint8_t md_cie:1; /* MD (ACL) or CIE (CIS) */
	uint8_t is_short:1; /* Short format, no Initial Portion or payload */
};

uint8_t *lll_hdt_tx_pkt_get(void);
uint8_t *lll_hdt_rx_pkt_get(void);
void lll_hdt_tx_pkt_build(const uint8_t *hpa, const uint8_t *crc_init,
			  const struct lll_hdt_hdr *hdr, const uint8_t *payload);
bool lll_hdt_rx_pkt_parse(const uint8_t *hpa, const uint8_t *crc_init,
			  uint16_t len_max, struct lll_hdt_hdr *hdr,
			  uint8_t *payload);
struct lll_conn_iso_stream;
struct pdu_cis;

void lll_hdt_cis_tx_pkt_set(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			    const struct pdu_cis *pdu_tx);
void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll);
bool lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			      struct pdu_cis *pdu_rx);
