/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/* LE HDT PHY packets are emulated using the LE 2M PHY radio mode. The radio
 * packet buffer has the nRF S0 and LENGTH octets, and the S1 placeholder octet
 * when the radio is configured to include it in RAM, followed by the Control
 * Header, the PDU Header Zone, the Payload Zone and the CRC-32.
 */
#define LLL_HDT_PKT_RADIO_HDR_SIZE (2U + OCTET3_LEN)
#define LLL_HDT_PKT_SIZE_MAX       (LLL_HDT_PKT_RADIO_HDR_SIZE + UINT8_MAX)

/* Control Header NESN and Initial Portion SN fields are 3 bits */
#define LLL_HDT_SN_MASK            BIT_MASK(3U)

/* Maximum payload window size */
#define LLL_HDT_WIN_MAX            4U

/* Rate Indicator values, Core v7.0 Vol 6, Part B, Table 2.53 */
#define LLL_HDT_RI_SHORT           0U
#define LLL_HDT_RI_2M              1U
#define LLL_HDT_RI_3M              2U
#define LLL_HDT_RI_4M              3U
#define LLL_HDT_RI_6M              4U
#define LLL_HDT_RI_7_5M            5U

/* Rx Portion RxAck P+k values */
#define LLL_HDT_RXACK_NONE         0U
#define LLL_HDT_RXACK_ACK          1U
#define LLL_HDT_RXACK_BITMAP8      2U
#define LLL_HDT_RXACK_BITMAP16     3U
#define LLL_HDT_RXACK_GET(map, k)  (((map) >> ((k) << 1)) & BIT_MASK(2U))

/* Short format and Link Quality SNR value when no SNR is available */
#define LLL_HDT_SNR_NONE           31U

/* Link Quality RSSI value when no RSSI is available */
#define LLL_HDT_RSSI_NONE          127

/* Result of parsing a received packet */
enum lll_hdt_rx_result {
	/* HPA-A, HEC-C or CRC check failed, the packet is ignored */
	LLL_HDT_RX_INVALID,
	/* Packet is valid */
	LLL_HDT_RX_VALID,
	/* Connection lost, Invalid Packet Format (0x49) */
	LLL_HDT_RX_FMT_ERR,
};

/* Link Quality extended header feature data */
struct lll_hdt_lq {
	int8_t rssi;
	uint8_t snr:5;
	uint8_t rate:3;
};

/* Packet format 1 payload P+k, described by LL Descriptor P+k */
struct lll_hdt_pl {
	const uint8_t *data;  /* First block transmitted, or the payload */
	uint16_t len;         /* Payload Length */
	uint16_t block_size;  /* BlockSize, length of blocks 0 to Nb - 1 */
	uint16_t block_map;   /* TxBlockMap, blocks in the Payload Zone */
	uint8_t nb:4;         /* Nb, index of the last block */
	uint8_t ll_id:2;      /* LLID */
	uint8_t valid:1;      /* All blocks received with valid CRC-32 */
};

/* Fields of a packet that are not part of the payload */
struct lll_hdt_hdr {
	uint16_t len;       /* Payload length, packet format 0 */
	uint8_t nesn:3;     /* NESN in the Control Header */
	uint8_t sn:3;       /* SN in the Initial Portion */
	uint8_t ll_id:2;    /* LLID in the Initial Portion */
	uint8_t ri:3;       /* Rate Indicator of a non-short format packet */
	uint8_t snr:5;      /* SNR in the short format PDU Control field */
	uint8_t md_cie:1;   /* MD (ACL) or CIE (CIS) */
	uint8_t is_short:1; /* Short format, no PDU Header Zone or Payload Zone */
	uint8_t is_cis:1;   /* CIS extended header feature numbering */
	uint8_t npi:1;      /* NPI feature, Null PDU with empty Payload Zone */
	uint8_t stop:1;     /* Stop feature, flow control STOP, ACL only */
	uint8_t has_lq:1;   /* Link Quality feature present */
	uint8_t has_rx:1;   /* Rx Portion present */
	uint8_t pf1:1;      /* Packet format 1 */
	struct lll_hdt_lq lq;

	/* Rx Portion, RxAck P+0 to P+3 and the RxBitmap P+k fields, omitted
	 * RxBitmap bits 8 to 15 are set.
	 */
	uint8_t rx_map;
	uint16_t rx_bitmap[LLL_HDT_WIN_MAX];

	/* Payloads P+0 to P+cnt-1, LL Descriptor P+k present when bit k of
	 * tx_map is set. Packet format 0 has one payload, P+0.
	 */
	uint8_t cnt;
	uint8_t tx_map;
	struct lll_hdt_pl pl[LLL_HDT_WIN_MAX];
};

uint8_t *lll_hdt_tx_pkt_get(void);
uint8_t *lll_hdt_rx_pkt_get(void);
void lll_hdt_tx_pkt_build(const uint8_t *hpa, const uint8_t *crc_init,
			  const struct lll_hdt_hdr *hdr, const uint8_t *payload);
enum lll_hdt_rx_result lll_hdt_rx_pkt_parse(const uint8_t *hpa, const uint8_t *crc_init,
					    uint16_t len_max, bool is_cis,
					    struct lll_hdt_hdr *hdr, uint8_t *payload);
void lll_hdt_rx_payload_copy(const struct lll_hdt_hdr *hdr, uint8_t k, uint8_t *dst);
uint16_t lll_hdt_pf1_pkt_len_get(uint8_t cnt, uint16_t pz_len);
enum lll_hdt_rx_result lll_hdt_rx_ack_get(const struct lll_hdt_hdr *hdr, uint8_t win,
					  uint8_t cpn, uint8_t sent, uint8_t *ack_cnt,
					  uint8_t *ack_mask);

struct lll_conn_iso_stream;
struct pdu_cis;

void lll_hdt_cis_tx_pkt_set(struct lll_conn_iso_stream *cis_lll, const uint8_t *crc_init,
			    const struct pdu_cis *pdu_tx);
void lll_hdt_cis_rx_pkt_set(struct lll_conn_iso_stream *cis_lll);
enum lll_hdt_rx_result lll_hdt_cis_rx_pkt_parse(struct lll_conn_iso_stream *cis_lll,
						const uint8_t *crc_init,
						struct pdu_cis *pdu_rx);
uint8_t lll_hdt_cis_ack_extra_get(void);
uint8_t lll_hdt_cis_rx_extra_get(void);
void lll_hdt_cis_rx_extra_copy(uint8_t i, struct pdu_cis *pdu_rx);
