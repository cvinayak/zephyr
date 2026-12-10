#!/usr/bin/env bash
# Copyright The Zephyr Project Contributors
# SPDX-License-Identifier: Apache-2.0

source ${ZEPHYR_BASE}/tests/bsim/sh_common.source

simulation_id="${BOARD_TS}_ll-throughput_hdt_pf1"
verbosity_level=2
EXECUTE_TIMEOUT=300

cd ${BSIM_OUT_PATH}/bin

Execute ./bs_${BOARD_TS}_tests_bsim_bluetooth_ll_throughput_prj_conf_overlay-hdt_pf1_conf \
  -v=${verbosity_level} -s=${simulation_id} -d=0 \
  -testid=central

Execute ./bs_${BOARD_TS}_tests_bsim_bluetooth_ll_throughput_prj_conf_overlay-hdt_pf1_conf\
  -v=${verbosity_level} -s=${simulation_id} -d=1 \
  -testid=peripheral

Execute ./bs_2G4_phy_v1 -v=${verbosity_level} -s=${simulation_id} \
  -D=2 -sim_length=150e6 $@ -argschannel -at=40

wait_for_background_jobs
