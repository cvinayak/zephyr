# Copyright (c) 2023 Nordic Semiconductor ASA
# SPDX-License-Identifier: Apache-2.0

if(NOT("${SB_CONFIG_NET_CORE_BOARD}" STREQUAL ""))
  set(NET_APP hci_ipc)
  set(NET_APP_SRC_DIR ${ZEPHYR_BASE}/samples/bluetooth/${NET_APP})

  ExternalZephyrProject_Add(
    APPLICATION ${NET_APP}
    SOURCE_DIR  ${NET_APP_SRC_DIR}
    BOARD       ${SB_CONFIG_NET_CORE_BOARD}
  )

  set(NET_APP_EXTRA_CONF_FILE ${NET_APP_SRC_DIR}/extra-iso-bt_ll_sw_split.conf)

  if(SB_CONFIG_TEST_HDT)
    list(APPEND NET_APP_EXTRA_CONF_FILE ${APP_DIR}/overlay-hdt-bt_ll_sw_split.conf)
  endif()

  if(SB_CONFIG_TEST_HDT_PACKET_FORMAT_1)
    list(APPEND NET_APP_EXTRA_CONF_FILE ${APP_DIR}/overlay-hdt_pf1-bt_ll_sw_split.conf)
  endif()

  set(${NET_APP}_EXTRA_CONF_FILE
    ${NET_APP_EXTRA_CONF_FILE}
    CACHE INTERNAL ""
  )

  native_simulator_set_primary_mcu_index(${DEFAULT_IMAGE} ${NET_APP})

  native_simulator_set_child_images(${DEFAULT_IMAGE} ${NET_APP})
endif()

native_simulator_set_final_executable(${DEFAULT_IMAGE})
