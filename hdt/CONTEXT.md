<!--
SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
SPDX-License-Identifier: Apache-2.0
-->

# HDT implementation context

Reference: `doc/services/connectivity/bluetooth/Core_v7.0.pdf`. Extract with
`pdftotext -layout Core_v7.0.pdf core.txt`; the line numbers below refer to
that text.

## Environment used for development

- West workspace: `west init -l zephyr`,
  `west config manifest.group-filter -- +babblesim`,
  `west update hal_nordic cmsis_6 mbedtls tf-psa-crypto nrf_hw_models bsim babblesim_base babblesim_ext_2G4_libPhyComv1 babblesim_ext_2G4_phy_v1 babblesim_ext_2G4_channel_NtNcable babblesim_ext_2G4_channel_multiatt babblesim_ext_2G4_modem_magic babblesim_ext_2G4_modem_BLE_simple babblesim_ext_libCryptov1`.
- BabbleSim: `gcc-multilib` needed, then `make everything -j` in
  `tools/bsim` with `BSIM_OUT_PATH` and `BSIM_COMPONENTS_PATH` set.
- Throughput test, baseline 780800 bps, about 20 s wall time:
  `west build -b nrf52_bsim -d /tmp/b/tp tests/bsim/bluetooth/ll/throughput`,
  copy `zephyr.exe` to
  `$BSIM_OUT_PATH/bin/bs_nrf52_bsim_native_tests_bsim_bluetooth_ll_throughput_prj_conf`,
  run `BOARD_TS=nrf52_bsim_native bash tests_scripts/gatt_write.sh`.
- CIS HDT test: `west build -b nrf52_bsim -d /tmp/b/cis
  tests/bsim/bluetooth/ll/cis -- -DEXTRA_CONF_FILE=overlay-hdt.conf`, copy
  `zephyr.exe` to
  `$BSIM_OUT_PATH/bin/bs_nrf52_bsim_native_tests_bsim_bluetooth_ll_cis_prj_conf_overlay-hdt_conf`,
  run `BOARD_TS=nrf52_bsim_native bash tests_scripts/connected_iso_hdt.sh`.
- No Zephyr SDK: export `ZEPHYR_TOOLCHAIN_VARIANT=host` for bsim builds.
- Compile check with HDT: extra conf `CONFIG_BT_SMP=n`,
  `CONFIG_BT_CTLR_PHY_HDT=y` via `-DEXTRA_CONF_FILE=...`.
- Unit tests: `pip install -r scripts/requirements-run-test.txt
  -r scripts/requirements-build-test.txt`, then
  `scripts/twister -p unit_testing -T tests/bluetooth/controller/ctrl_phy_update`.

## Spec facts (Core v7.0)

### PHY and HCI values
- PHY bit-field (LL PDUs, HCI TX_PHYs/RX_PHYs): bit 4 = LE HDT.
- HCI PHY value in LE PHY Update Complete / LE Read PHY: 0x05 = LE HDT.
- LE Set PHY PHY_Options is 2 octets: bits 0-1 Coded preference, bits 2-6
  HDT2/HDT3/HDT4/HDT6/HDT7.5, bit 7 prefer 64-bit MIC, bits 8-9 packet
  format (0 none, 1 PF0, 2 PF1), bit 10 force key refresh (EKS).
- `HCI_LE_Set_HDT_Default_Parameters` OCF 0x00BC: Preferred_MIC_Length
  (1 = 64-bit, 2 = 128-bit, default 2), Preferred_Packet_Format (default 0),
  Preferred_ACL_Rates (2 octets, default 0x001F).
- `HCI_LE_Set_HDT_Parameters_Test` OCF 0x00BD.

### LE features (all in the extended feature set)
76 Encryption Key Schedule, 77 High Data Throughput, 78 Rx HDT6,
79 Tx HDT6, 80 Rx HDT7.5, 81 Tx HDT7.5, 82 HDT Packet Format 1,
83 Link Quality Feedback, 84 ISO Broadcaster on HDT, 85 Sync Receiver on
HDT. HDT requires Encryption with Diversifiers, Data Length Extension,
Encryption Key Schedule and CSA#2 (4.6.54).

### LL control PDUs
- 0x40 `LL_ENC_ECDH_REQ`, 0x41 `LL_ENC_ECDH_RSP`, 0x42 `LL_HDT_CONFIG_REQ`,
  0x43 `LL_HDT_CONFIG_RSP`, 0x44 `LL_HDT_LQF_REPORTING_IND`,
  0x45 `LL_CIG_CONFIG_REQ`, 0x46 `LL_CIG_CONFIG_RSP`.
- `LL_PHY_REQ/RSP` [v2]: TX_PHYS, RX_PHYS, then 1 octet: Refresh (bit 0),
  MIC_Length (bit 1).
- `LL_PHY_UPDATE_IND` [v2]: PHY_C_TO_P, PHY_P_TO_C, Instant, then Refresh,
  MIC_Length and Address (5 octets, the HPA used after the instant).
- `LL_LENGTH_REQ/RSP` [v2]: adds PHY_S (0 GFSK, 1 HDT).
- `LL_HDT_CONFIG_REQ/RSP`: octet 0 window sizes (ACL Rx, max CIS Tx, max CIS
  Rx; 2 bits each, value - 1), ACL_RX_Rates (2 octets),
  Max_ACL_RX_Octets_Per_Packet (2 octets).

### HDT Packet Address (2.7.1.1, line ~139158)
40-bit random per ACL (Central generates on first switch to HDT, sent in
`LL_PHY_UPDATE_IND`, kept for the connection lifetime) and per CIS (sent in
`LL_CIS_IND`). Must not be 0x8E_8942_BED6 or in use. u = HPA[31:0] mod 15 + 1.

### Packet (2.7)
- Control Header: HPA-A (16 bits, HPA[39:24]), NESN (3), PFI (1), RI (3),
  RFU (1), PDU Control (9), HEC-C (24). Always 2 Mb/s coding 1/2.
- RI: 000 short format, 001 HDT2, 010 HDT3, 011 HDT4, 100 HDT6, 101 HDT7.5.
- PDU Control: short format MD/CIE (1), RFU (3), SNR (5); PF0 9-bit length
  of PDU Header Zone + Payload Zone excluding CRC; PF1 header zone length
  (6), PHY INT (2), RFU (1).
- PDU Header Zone Initial Portion (1 octet, ACL): bit 0 XHP, bit 1 RxPP,
  bit 2 MD (CIE on CIS), bits 3-5 SN, bits 6-7 LLID (PF0); PF1 bit 6 TxPP,
  bit 7 RFU.
- Extended header features for ACL: 1 length (mandatory in PF0 when XH
  present), 2 Link Quality, 4 Stop, 5 NPI (Null PDU, PF0 only).
- Short format: no header zone, no payload; acknowledges complete payloads
  only. Sent when nothing to send.
- PF0: one PDU, single CRC32 over header zone and payload.
- CRC32 polynomial x^32+x^26+x^23+x^22+x^16+x^12+x^11+x^10+x^8+x^7+x^5+x^4+
  x^2+x+1; ACL/CIS init = CRCInit[23:0] | (CRCInit[7:0] ^ 0xFF) << 24.
- HEC 24-bit polynomial x^24+x^10+x^9+x^6+x^4+x^3+x+1, initialized from HPA.

### Acknowledgment (4.5.9.2)
- Payload window 1..4 per direction, fixed while on HDT (HDT Config).
- SN = CurrentPayloadNumber[2:0], NESN = ExpectedPayloadNumber[2:0].
- PF0 sends only the first payload in the window. With window 1 the scheme
  is a 3-bit SN/NESN counter: payload acked when the peer's NESN equals
  SN + 1; a received PF0 payload is new when its SN equals the local NESN.
- Nothing to send: short format, or PF0 with NPI, or PF1 without Tx Portion.

### Data length (4.5.10)
Two parameter sets, GFSK and HDT. HDT octets 27..8175, time 265..3357 us.

## Emulation model

- Radio: nRF 2M mode for `PHY_HDT` at HDT2; ready/chain delays as 2M.
  HDT3 and faster rates use the Nordic proprietary 4M mode when
  `CONFIG_BT_CTLR_PHY_4M` is enabled (M9), with 4M delays and air time.
- Access address: HPA[31:0].
- Radio packet: S0 = 0, LENGTH = number of octets that follow, then the
  Control Header packed LSB first into 8 octets (57 bits, 7 pad bits), then
  for PF0 the PDU Header Zone, payload and CRC32 (little endian). Short
  format has only the Control Header. nRF 24-bit CRC stays enabled.
- FEC, puncturing, symbol mapping, preamble (STS/GI/LTS) and terminating
  symbols are not emulated. Whitening is the nRF hardware whitening.
- Max emulated payload = 255 - 8 - 1 - 4 = 242 octets.
- Scheduling uses the air time of the emulated packet in the radio mode
  used (2M, or 4M for HDT3 and faster).
- Only interoperable with the same emulation (nRF boards, nrf52_bsim).

## Implementation notes

- `PHY_GFSK(phy)` maps `PHY_HDT` to `PHY_2M` and `PDU_HDT_EXTRA(phy)` adds
  13 octets (Control Header 8, Initial Portion 1, CRC32 4) to air time
  macros in `pdu.h`.
- `lll_conn.hdt`: `hpa[5]`, `hpa_valid`, `sn`, `nesn` (3-bit). Reset on
  connection setup in `ull_central.c` and `ull_adv.c`.
- HPA: `ull_conn_hpa_generate()` / `ull_conn_hpa_is_valid()` in `ull_conn.c`.
  Stored in `lll_conn.hdt` at the PHY Update instant
  (`pu_apply_phy_update`).
- LLCP context `pu.hpa_present`, `pu.hpa`: set by Central when
  `c_to_p_phy == PHY_HDT`, by decode when the PDU is v2 length.
- PHY time restriction: `PHY_HDT` is used for `phy_tx_time` when 2M or no
  slower PHY is involved; `ull_conn_lll_max_tx_octets_get` deducts
  `PDU_HDT_OVERHEAD_SIZE`.

- Radio HAL (`hal/radio_hdt.h`, nRF implementation
  `hal/nrf5/radio/radio_hdt.c`): `radio_hdt_tx_pkt_set()` /
  `radio_hdt_rx_pkt_parse()` build and parse the packet in static radio
  buffers, `radio_hdt_rx_payload_copy()` copies a received payload. The
  LLL (`lll_hdt.c`, shared by ACL, CIS and BIS) passes packet fields and
  payloads and keeps ack, payload windows and PF1 selection. HEC-C is a bitwise 24-bit LFSR preset with bit-reversed
  HPA[23:0] over the first 33 Control Header bits. CRC32 uses
  `crc32_ieee_update()` with preset bitrev32(CRCInit | (CRCInit[7:0] ^ 0xFF)
  << 24).
- Ack: `isr_rx_pdu()` uses `lll->hdt.sn/nesn` (3-bit) on HDT: acked when
  NESN == SN + 1, new when SN == NESN and not short format. A transmitted
  short format is never acked, `lll->empty` is cleared on the next rx.
  `lll->sn/nesn` are incremented together so GFSK continues after HDT.
- AA: `radio_aa_set(lll->hdt.hpa)` in `lll_central.c`/`lll_peripheral.c`
  prepare when `phy_rx == PHY_HDT`; nRF CRC24 with CRCInit is kept.
- `RADIO_PKT_CONF_FLAGS` PHY field is 3 bits: always pass `PHY_GFSK(phy)`.
- Max tx octets capped at 242 in `ull_conn_lll_max_tx_octets_get()`.
- Payload length is checked against `max_rx_octets_get()` before copying.

### CIS (M6)

- LLCP: `LL_CIS_REQ` [v2] and `LL_CIS_IND` [v2] structs in `pdu.h`; the
  Central sends v2 when the CIS PHY is `PHY_HDT`, only the HDT2 rate,
  Config_ID 0, payload window size 1, no MIC.
- `lll_conn_iso_stream.hdt`: `hpa[5]`, `sn`, `nesn` (3-bit). The Central
  generates the HPA in `ll_cis_create()`; AA = HPA[31:0], PCA-H = HPA[4] is
  sent in `LL_CIS_IND` [v2]. The Peripheral rebuilds the HPA from the AA and
  PCA-H.
- `LLL_CIS_SN_INC()` / `LLL_CIS_NESN_INC()` in `lll_conn_iso.h` increment the
  1-bit and, on HDT, the 3-bit counters together (including payload flush).
- `lll_hdt_cis_tx_pkt_set()` / `lll_hdt_cis_rx_pkt_set()` are the HDT arm of
  the encryption `if` chains in `lll_central_iso.c` / `lll_peripheral_iso.c`.
  `lll_hdt_cis_rx_pkt_parse()` is called in `isr_rx` before the CRC check; it
  translates the 3-bit acknowledgment into the 1-bit `nesn`/`sn` of the
  `pdu_cis` so the existing ISR logic is unchanged:
  `nesn = acked ? sn ^ 1 : sn`, `sn = new ? nesn : nesn ^ 1`.
- CRC init is the ACL `crc_init`; the radio CRC24 stays enabled and the HDT
  CRC32 is checked in software.
- Host: `cig_phy_to_hci()` in `subsys/bluetooth/host/iso.c` maps
  `BT_GAP_LE_PHY_HDT` to HCI CIG PHY BIT(4).
- Max_PDU is capped at 242 on HDT (`ull_central_iso.c` CIG parameters,
  `ull_llcp_cc.c` Peripheral `LL_CIS_REQ` check).
- Not done: encryption, payload windows > 1, `HCI_LE_Set_CIG_Parameters`
  [v2].

### Feature Page Exchange (M8a)

- `BT_CTLR_EXTENDED_FEAT_SET` (selected by `BT_CTLR_PHY_HDT`): page 0 bit 63,
  page 1 via `LL_FEAT_PAGE1`, `LL_FEAT_MAX_PAGE` = 1.
- PDUs `LL_FEATURE_EXT_REQ/RSP` (0x2B/0x2C, 27 octets: Max_Page, Page,
  24 feature octets) in `pdu.h`; encode/decode in `ull_llcp_pdu.c`.
- Procedure `PROC_FEATURE_PAGE_EXCHANGE` in `ull_llcp_common.c` (local and
  remote FSMs). Peer page 1 stored in `conn->llcp.fpe` (`features_peer`,
  `valid`, `max_page`). `LL_UNKNOWN_RSP` sets `valid` with zero features.
- `ull_llcp.c` `hdt_feature_page_exchange()` enqueues Feature Exchange (if
  `fex` not valid) and page 1 before `ull_cp_phy_update()` /
  `ull_cp_cis_create()` with HDT. `feature_peer_hdt()` gates the Central
  `LL_PHY_UPDATE_IND` choice and `lp_cc_initial_checks()`.
- A received `LL_FEATURE_EXT_REQ` also stores the sender's page in
  `conn->llcp.fpe`, so the Central knows page 1 when the Peripheral
  initiates an HDT PHY update.
- HCI LE Read All Local Supported Features (0x0087) and LE Read All Remote
  Features (0x0088) report pages 0..1; the remote command runs Feature
  Exchange and page 1 and completes with the LE Read All Remote Features
  Complete event.

### HDT Configuration Exchange (M8b)

- HCI 0x00BC `le_set_hdt_default_params()` -> `ll_hdt_default_params_set()`
  in `ull_conn.c` (defaults MIC 128, PF any, rates 0x1F).
- `conn->hdt_pref` (`rates`, `mic_64`, `pkt_fmt`) set at connection setup
  (`ull_conn_hdt_pref_init()` in `ull_central.c`/`ull_adv.c`) and by
  `HCI_LE_Set_PHY` with HDT (`ll_phy_hdt_opts_set()`).
- `ull_conn_hdt_rates_get()` returns the contiguous rates from the lowest
  among the radio's (`radio_hdt_rates_get()`, HDT2, or HDT2..7.5 with
  `CONFIG_BT_CTLR_PHY_4M`) and preferred.
- Procedure `PROC_HDT_CONFIG` in `ull_llcp_common.c`; local values built by
  `hdt_cfg_local_get()` into `ctx->data.hdt_cfg`; peer values in
  `conn->llcp.hdt_cfg` (`valid` set by REQ, RSP or `LL_UNKNOWN_RSP`).
  The local request is skipped when already valid or the peer has no HDT.
- `ull_llcp.c` `hdt_prerequisites()` queues Feature Exchange, page 1 and
  HDT config as needed before an HDT PHY update or HDT CIS.
- `ull_conn_lll_max_tx_octets_get()` caps HDT Tx by the peer
  Max_ACL_RX_Octets_Per_Packet.

### HDT Data Length Update (M8c)

- `struct pdu_data_llctrl_length_req_rsp_v2` adds PHY_S (len 10). Only
  PHY_S = 1 selects the HDT set; absent or other values mean GFSK. The RSP
  PHY_S is ignored, the REQ's `ctx->data.dle.phy_s` decides.
- `lll->dle_hdt` {local, remote, eff}; init in `dle_hdt_init()`: local is
  max supported (242 / 1064 us emulated), remote refConnDflt 256 / 1178.
  Eff floor 27 octets / 265 us. `radio_hdt_time_get(octets, lowest RI)` gives the time.
- `ull_dle_update_eff*_phy_s()` dispatch on PHY_S; DLE procedure in
  `ull_llcp_common.c` passes `ctx->data.dle.phy_s` everywhere. An HDT DLE
  needs `feature_peer_hdt`; UNKNOWN_RSP/REJECT just completes it.
- `hdt_prerequisites()` queues the HDT DLE once (`hdt_cfg.dle_queued`).
- `ull_cp_hdt_data_length_update()` / `ll_length_req_v2_send()` for HCI
  0x00AA. `le_data_len_change()` sends event v2 when the ntf PDU carries
  PHY_S.
- `max_rx_octets_get()` (LLL) and `ull_conn_lll_max_tx_octets_get()` use
  `dle_hdt.eff` while `phy_rx`/`phy_tx` is HDT.
- HCI Read Maximum / Read Suggested Default / Write Suggested Default Data
  Length [v2] take or return the HDT set when PHY_S selects HDT.

### PF0 Extended Header, rates and per-event PHY (M9a, M9b)

- `lll_hdt.c` PF0 codec: Rx Portion, Extended Header (data length, Link
  Quality, ACL Stop, NPI, CIS NPI, Additional Feature Flags, unknown
  features skipped by length). Format violations terminate the ACL or CIS
  with Invalid Packet Format (0x49), via `hdt.fmt_err`.
- ACL STOP/GO: unacked data is held while the peer signals STOP; STOP is
  sent when no Rx buffer is available, as an NPI packet when there is no
  data.
- Rates: highest rate received by both peers, at the ACL PHY update instant
  and from the `LL_CIS_REQ` [v2] Rates; `hdt.ri` goes in the packet header.
  The LL stores only the RI (ACL `hdt.ri`, CIS `hdt.ri` Tx and `hdt.ri_rx`).
  The radio HAL maps RI to the radio PHY (`radio_hdt_phy_get()`: HDT3+ on the
  4M radio mode when enabled, else 2M) and air time (`radio_hdt_time_get()`).
  The BIG uses HDT4 when `radio_hdt_rates_get()` has it, else HDT2.
- CIS channel identifier on HDT is HPA[39:24] ^ HPA[15:0]
  (`lll_chan_id_hpa()`, `LLL_CIS_CHAN_ID()`), as for BIS.
- ULL applies the PHY update instant while the previous LLL event may still
  run. `lll_conn_phy_event_latch()`, called in the Central and Peripheral
  `prepare_cb` after `lll_conn_prepare_reset()`, copies the radio PHYs
  (`radio_hdt_phy_get(ri)` for HDT) and `ri` into `hdt.*_event`. `LLL_CONN_PHY_TX/RX()` and
  `LLL_CONN_PHY_TX_HDT/RX_HDT()` use the latched values; so does
  `ull_conn_lll_max_tx_octets_get()`.
- ULL-written and LLL-written `hdt` bit-fields are separated by `:0` in
  `lll_conn.h` and `lll_conn_iso.h`, so a read-modify-write in one context
  does not overwrite bits written by the other.
- bsim build list: `tests/bsim/bluetooth/ll/compile.sh` and
  `tests/bsim/bluetooth/ll/cis/compile.sh` build the `overlay-hdt*.conf`
  images.

### ACL packet format 1 and payload windows (M9d)

- Feature bit 82 (LE HDT Packet Format 1) is set with HDT. The local ACL
  Rx window in `LL_HDT_CONFIG_REQ/RSP` is
  `MIN(PDU_HDT_ACL_RX_WIN_MAX, CONFIG_BT_CTLR_RX_BUFFERS)`, an Rx buffer
  per payload; Max_ACL_RX_Octets_Per_Packet is the window times the HDT
  max Rx octets.
- `hdt.win_tx` (ULL) is the peer ACL Rx window when both peers have bit 82,
  the HDT configuration is valid and the Host allows PF1, else 1. Set at
  the instant entering HDT Tx, set to 1 by `pu_hdt_pf1_stop()` while
  waiting for an instant that stops HDT Tx: after the switch the 1-bit
  NESN does not tell how many payloads in flight were received.
- `lll_hdt.c`: `hdt_hz_build()` writes the Tx Portion (DscType 01 per
  payload), `hdt_pf1_build()` the payload zone with a CRC32 per block,
  HEC-P over the header zone, payload zone padded to 16 when 1..15
  octets. `hdt_pf1_parse()` parses Rx/Tx/XH Portions and DscType 01..11;
  `struct lll_hdt_hdr` `pl[]` describes the payloads, copied on demand by
  `lll_hdt_rx_payload_copy()`.
- `lll_conn.c` Tx: `hdt_pf1_tx_units_get()` takes payloads after
  CurrentPayloadNumber from the head Tx node fragments and the following
  Tx nodes, within 255 octets and the peer Max_ACL_RX_Octets_Per_Packet,
  lengths in `hdt.tx_len[]`, `hdt.sent` bit k per payload. Not used on
  encrypted connections or while sending STOP.
- Ack: `lll_hdt_rx_ack_get()` bounds NESN by `hdt.sent`; each extra ack
  advances SN and `hdt_tx_ack()` releases fully acked Tx nodes after the
  Rx ISR.
- Rx: `hdt_rx_pkt_parse()` finds ExpectedPayloadNumber and the valid
  payloads in sequence; extras are accepted while Rx buffers remain
  (reserved ones kept) and enqueued by `hdt_rx_enqueue()`.
- Limitations: no Rx Portion sent (out of order payloads resent), Tx
  payloads are a single block, 255 octet emulated packet, CPU time for the
  extra copies in the Rx ISR not modelled on bsim, PHY update instant
  reached without an ack exchange after `win_tx` is reduced leaves the
  1-bit SN ambiguous.

### CIS packet format 1 and payload windows (M9e)

- Local CIS windows in `LL_HDT_CONFIG_REQ/RSP`: Tx 4 when PF1 is allowed
  (`ull_conn_hdt_cis_win_tx_get()`), Rx
  `MIN(PDU_HDT_CIS_WIN_MAX, CONFIG_BT_CTLR_ISO_RX_BUFFERS)`.
- `lp_cc_hdt_set()` (`ull_llcp_cc.c`) sets rates, 4M flags, `hdt.win_tx`,
  `hdt.win_rx` and the LL_CIS_REQ [v2] Payload Window Sizes when the PDU
  is encoded, after the Feature Page and HDT Config exchanges queued
  before CIS Create complete. Windows are the smaller of local and peer,
  1 without bit 82 or a valid HDT configuration. Peripheral validates the
  windows in `rp_cc_check_phy()` and sets them in `ull_peripheral_iso.c`.
- `lll_hdt.c`: `hdt_cis_pf1_tx_units_get()` takes the Tx nodes with
  consecutive payload numbers from the current one, within `win_tx`, the
  remaining BN and the PF0 packet length of Max_PDU (subevent length and
  CIG timing unchanged). PF1 used when NPI is clear and more than one
  payload fits.
- Rx: PF1 parse bounds acks to the payloads sent and new payloads to
  `win_rx`. The first ack and payload use the 1-bit SN / NESN path of
  the CIS ISRs; `lll_hdt_cis_ack_extra_get()` repeats the Tx ack, and
  `lll_hdt_cis_rx_extra_copy()` enqueues each extra payload with an ISO
  Rx buffer (`hdt_rx_extra_enqueue()` in the Central and Peripheral ISO
  LLL).
- Limitation: extra payloads only fit when SDUs are shorter than Max_PDU
  and BN > 1.
- Tests: `cis.hdt_pf1` (60 octet SDUs, BN 2) has every CIS event in one
  PF1 packet with 2 payloads and CIE in SE1. `cis.hdt_pf1_mixed_sdu`
  sends every fourth SDU with 200 octets (Max_PDU), so the events with it
  use PF0 with one payload per subevent; receivers check SDU lengths.

### BIS and ISO Sync Receiver (M11)

- BIGInfo PHY field 4 is HDT; the HDT BIS access address is from the
  SHPA in the BIGInfo. Only PF0 with one payload per PDU, no control
  subevent on HDT, unencrypted BIGs only, Max_PDU up to 242 (so BN 2 for a
  247 octet SDU, which needs enough ISO Tx buffers).
- `ull_sync_iso.c` rejects an HDT BIGInfo when HDT is disabled, the BIG is
  encrypted or Max_PDU is too large; `hci.c` lets the BIGInfo report
  through for HDT (`HCI_AUX_PHY_TO_HCI_PHY(4)` is `BT_HCI_LE_PHY_HDT`).
- HDT4 (4M radio mode, nRF54L only) and HDT2 do not interoperate on a BIS,
  the rate is chosen at build time.
- With `CONFIG_BT_CTLR_PHY_4M=y` and `CONFIG_BT_CTLR_PHY_HDT=n`, an
  unencrypted BIG on LE 2M uses `lll->phy = PHY_4M` (4M radio mode and
  timing) in `ull_adv_iso.c` and `ull_sync_iso.c`; `PHY_LL()` maps it back to
  LE 2M for the BIGInfo and HCI events. Samples: `overlay-phy-4m.conf`,
  bsim scenario `bluetooth.audio_samples.bsim.bap_broadcast_sink.phy_4m`
  (nrf54l15bsim, script in `tests_scripts_phy_4m/`). The nRF54L RADIO
  4 Mbps mode is modelled by
  `zephyr/patches/nrf_hw_models/0001-RADIO-Add-Nordic-proprietary-4-Mbps-mode-support.patch`
  (`west patch apply`); without it the model rejects `MODE=9`.
- Host: `big_phy_to_hci()` maps `BT_GAP_LE_PHY_HDT` (BIT(5)) to the HCI
  BIG PHY BIT(4). BAP Broadcast Source verifies HDT QoS as 2M; the sink
  reports the BIGInfo PHY in `qos->phy`.

### bsim targets

- Radio RAM header is S0, LEN and the S1 placeholder only with
  `OCTET3_LEN` 1 (`pdu_vendor.h`); nRF54L builds without it, so
  `LLL_HDT_PKT_RADIO_HDR_SIZE` is `2U + OCTET3_LEN` and the S1 octet is
  cleared only when present. Writing it unconditionally overwrote the
  first Control Header octet, failing HPA-A / HEC-C on the peer.
- nRF5340 cpuapp: the throughput test's `sysbuild.cmake` appends
  `overlay-hdt-bt_ll_sw_split.conf` (and the PF1 one) to the hci_ipc
  configuration when `SB_CONFIG_TEST_HDT` (`_PACKET_FORMAT_1`) is set.
- Throughput pass check needs the last 1 s measurement of each role to
  cover a period with both writing; on nRF54L the HDT PHY update lands
  later, so PF1 uses a smaller peripheral count there.
- bsim scripts derive `BOARD_TS` from `BOARD`; set `BOARD` when running
  `tests_scripts/*.sh` manually for a non nrf52 target.

## Risks

- CPU time in `lll_conn_isr_rx` within tIFS (150 us): RX CRC32 plus TX
  build with CRC32 over up to 243 octets. Software nibble-table CRC32 is
  roughly 14 cycles/octet: ~55 us each at 64 MHz, ~27 us at 128 MHz.
  bsim models no CPU time; measure on hardware with debug pins. Mitigation:
  build the TX packet earlier (deferred), or use a hardware CRC.
- Emulated packets only interoperate with the same emulation.

## Code map

- Kconfig: `subsys/bluetooth/controller/Kconfig`, `Kconfig.ll_sw_split`.
- Features: `subsys/bluetooth/controller/include/ll_feat.h`.
- HCI: `subsys/bluetooth/controller/hci/hci.c`,
  `include/zephyr/bluetooth/hci_types.h`.
- LLCP PHY: `subsys/bluetooth/controller/ll_sw/ull_llcp_phy.c`,
  `ull_llcp_pdu.c`, `ull_conn.c` (`ll_phy_*`).
- LLL ACL: `subsys/bluetooth/controller/ll_sw/nordic/lll/lll_conn.c`,
  `ll_sw/lll_conn.h`, `ll_sw/pdu.h`.
- Radio HAL: `subsys/bluetooth/controller/ll_sw/nordic/hal/nrf5/radio/`.
- Host PHY: `subsys/bluetooth/host/conn.c`, `hci_core.c`,
  `include/zephyr/bluetooth/conn.h`, `include/zephyr/bluetooth/gap.h`.
- LLL ISO: `nordic/lll/lll_central_iso.c`, `lll_peripheral_iso.c`,
  `ll_sw/lll_conn_iso.h`; ULL ISO: `ull_central_iso.c`,
  `ull_peripheral_iso.c`, LLCP `ull_llcp_cc.c`.
- Tests: `tests/bluetooth/controller/ctrl_*`,
  `tests/bsim/bluetooth/ll/throughput`, `tests/bsim/bluetooth/ll/cis`.
