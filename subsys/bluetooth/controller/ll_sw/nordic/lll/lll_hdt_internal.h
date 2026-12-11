/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

enum radio_hdt_rx_result lll_hdt_rx_ack_get(const struct radio_hdt_hdr *hdr, uint8_t win,
					    uint8_t cpn, uint8_t sent, uint8_t *ack_cnt,
					    uint8_t *ack_mask);

struct lll_conn_iso_stream;
struct pdu_cis;

void lll_hdt_cis_tx_pkt_set(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			    const struct pdu_cis *pdu_tx);
void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll);
enum radio_hdt_rx_result lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll,
						  const uint8_t *crc_init,
						  struct pdu_cis *pdu_rx);
uint8_t lll_hdt_cis_ack_extra_get(void);
uint8_t lll_hdt_cis_rx_extra_get(void);
void lll_hdt_cis_rx_extra_copy(uint8_t i, struct pdu_cis *pdu_rx);
