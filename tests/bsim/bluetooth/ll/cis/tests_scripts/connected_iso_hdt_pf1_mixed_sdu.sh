#!/usr/bin/env bash
# Copyright The Zephyr Project Contributors
# SPDX-License-Identifier: Apache-2.0

source ${ZEPHYR_BASE}/tests/bsim/sh_common.source

# Connected ISO on the LE HDT PHY using packet format 1: a Central connects to
# 2 Peripherals and establishes 1 CIS each (2 CIS in a CIG), burst number 2,
# every fourth SDU as long as the Max_PDU transmitted as one payload per packet
simulation_id="${BOARD_TS}_connected_iso_hdt_pf1_mixed_sdu"
verbosity_level=2
EXECUTE_TIMEOUT=300

cd ${BSIM_OUT_PATH}/bin

Execute ./bs_${BOARD_TS}_tests_bsim_bluetooth_ll_cis_prj_conf_overlay-hdt_pf1_mixed_sdu_conf \
  -v=${verbosity_level} -s=${simulation_id} -d=0 -testid=central

Execute ./bs_${BOARD_TS}_tests_bsim_bluetooth_ll_cis_prj_conf_overlay-hdt_pf1_mixed_sdu_conf \
  -v=${verbosity_level} -s=${simulation_id} -d=1 -testid=peripheral

Execute ./bs_${BOARD_TS}_tests_bsim_bluetooth_ll_cis_prj_conf_overlay-hdt_pf1_mixed_sdu_conf \
  -v=${verbosity_level} -s=${simulation_id} -d=2 -testid=peripheral

Execute ./bs_2G4_phy_v1 -v=${verbosity_level} -s=${simulation_id} \
  -D=3 -sim_length=30e6 $@

wait_for_background_jobs
