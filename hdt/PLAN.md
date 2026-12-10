<!--
SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
SPDX-License-Identifier: Apache-2.0
-->

# Bluetooth Core v7.0 HDT support in the Zephyr Controller (ll_sw)

Working notes for branch `copilot/avoid-packing-1-bit-flags` (fetch locally as
`github_hdt`). Not intended for upstream; drop `hdt/` and
`doc/services/connectivity/bluetooth/Core_v7.0.pdf` before upstreaming.

Status legend: `[x]` done, `[~]` in progress, `[ ]` pending.

## Goal

1. `tests/bsim/bluetooth/ll/throughput` (central_gatt_write and
   peripheral_gatt_write samples) runs with the connection on the LE HDT PHY.
2. CIS on the LE HDT PHY, for LE Audio.

The LE HDT PHY is emulated on air by the nRF 2M radio mode, for every HDT
rate (no SoC with HDT radio registers yet). Everything above the radio mode
(HCI, LLCP, packet format, acknowledgment scheme, CRCs) follows Core v7.0.

## Scope decisions

- Encryption is skipped. HDT mandates Encryption Key Schedule (Vol 6 Part B
  4.6.54); it is not implemented. The Controller refuses to switch an
  encrypted ACL to HDT and refuses to start encryption on HDT. The HDT
  throughput test scenario disables SMP.
- Packet format 0 and the short format first, payload window size 1.
  Packet format 1, blocks and windows > 1 later.
- Emulated payload is capped by the 8-bit radio length field (see
  CONTEXT.md, "Emulation model").

## Milestones

### M0: Plan and context
- [x] `hdt/PLAN.md` and `hdt/CONTEXT.md`

### M1: Infrastructure (no behavior change when HDT is disabled)
- [x] Kconfig: `BT_CTLR_PHY_HDT_SUPPORT`, `BT_CTLR_PHY_HDT` (EXPERIMENTAL)
- [x] `hci_types.h`: LE feature bits 76..85, HDT PHY bits/values,
      PHY_Options bits
- [ ] `ll_feat.h`: HDT feature bits; moved to M7, bits >= 64 need the
      extended feature set exchange (`LL_FEATURE_EXT_REQ`)
- [x] `pdu.h`: `PHY_HDT`, LL control opcodes 0x40..0x46, `phy_req/rsp/upd_ind`
      v2 and `hdt_config_req/rsp` structs, HDT air time in `PDU_US`
- [x] `lll_conn.h`: widen PHY bit-fields for `PHY_HDT` (BIT(4)), HPA and
      3-bit SN/NESN state

### M2: HCI and Host
- [x] LE Set PHY / Set Default PHY accept HDT (bit 4), 2-octet PHY_Options
      (HDT preferences accepted and ignored, Controller may override)
- [x] LE Read PHY / LE PHY Update Complete report HDT as 0x05
- [ ] LE Set HDT Default Parameters (OCF 0x00BC); moved to M7
- [x] Host: `BT_GAP_LE_PHY_HDT`, `bt_conn_le_phy_update()` with HDT, HDT in
      `bt_conn_info` PHY

### M3: LLCP
- [x] PHY update to/from HDT: both directions HDT or both GFSK, HPA in
      `LL_PHY_UPDATE_IND` [v2] Address field, v2 lengths accepted for
      `LL_PHY_REQ/RSP/UPDATE_IND`; REQ/RSP sent as v1
- [x] Peripheral terminates on asymmetric HDT, missing, invalid or changed
      Address (Invalid LL Parameters)
- [ ] HDT Configuration Exchange (`LL_HDT_CONFIG_REQ/RSP`); optional, moved
      to M7, peer request gets `LL_UNKNOWN_RSP`
- [x] Refuse HDT on encrypted links (encryption not implemented)
- [x] Unit tests: `ctrl_phy_update` passes (HDT disabled in the suite)

### M4: Radio HAL and LLL data path (PF0 and short format)
- [x] HAL: `PHY_HDT` mapped to nRF 2M; access address from HPA
- [x] LLL ACL: HDT Control Header with HEC-C, PDU Header Zone Initial
      Portion, CRC32, 3-bit SN/NESN, short format for ack-only packets
- [x] Timing: air time of the emulated packet on 2M
- [ ] Measure ISR CPU time (CRC32) on nrf52/nrf54l15dk against tIFS

### M5: Throughput test on HDT
- [x] `tests/bsim/bluetooth/ll/throughput`: HDT scenario (overlay, script,
      `tests.yaml`), passes on `nrf52_bsim`: 644160 bps on HDT
      (780800 bps on 2M; 251 octet PDUs fragment into 242 + 9)
- [ ] Build-only check for `nrf54l15dk/nrf54l15/cpuapp`

### M6: CIS on HDT (LE Audio)
- [ ] `LL_CIS_REQ` [v3], `LL_CIS_IND` [v2] (HPA per CIS), CIS payload window
- [ ] HCI Set CIG Parameters / CIS Established with HDT
- [ ] LLL central/peripheral ISO HDT framing, CIE in Initial Portion
- [ ] bsim CIS scenario on HDT

### M7: Later
- [ ] Packet format 1, blocks, payload window 2..4, Rx/Tx Portions
- [ ] `LL_LENGTH_REQ/RSP` [v2] PHY_S, separate HDT data length set
- [ ] Link Quality Feedback, HDT6/HDT7.5 rate selection
- [ ] BIS on HDT, HDT test mode commands
- [ ] Encryption Key Schedule (prerequisite for compliant HDT)

## Test budget

- Unit tests only for the LLCP suites touched.
- bsim throughput test at M5, CIS bsim at M6.
- One build-only nRF54L15 build per milestone when a toolchain is available.

## Slides

`hdt/slides/hdt_overview.pptx` and its PDF export: message sequence chart
(HCI and LL PDUs), CPU timing against TX/RX, PDU timeline and measured
throughput. Regenerate with `python3 hdt/slides/make_slides.py` (needs
python-pptx; PDF via LibreOffice).
