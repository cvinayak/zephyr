/*
 * Copyright (c) 2022 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stddef.h>

#include <zephyr/kernel.h>

#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#include "bs_types.h"
#include "bs_tracing.h"
#include "time_machine.h"
#include "bstests.h"

/* There are 13 iterations of PHY update every 5 seconds, and based on actual
 * simulation COUNT iterations are sufficient to finish these iterations with
 * a stable 2M throughput value to be verified. If Central and Peripheral take
 * different duration to complete these iterations, the test will fail due to
 * the throughput calculated over one second duration will be low due to the
 * connection being disconnected before the other device could complete all the
 * iterations.
 * If the PHY and connection update iterations complete before the below number
 * of iterations, then a COUNT_THROUGHPUT number of write operations are
 * performed and throughput calculated. Note, `count` value in the central and
 * peripheral sample is referenced using a pointer and the pointer will be used
 * to setup the throughput measurement countdown.
 */
#if defined(CONFIG_TEST_HDT_PACKET_FORMAT_1) && defined(CONFIG_SOC_COMPATIBLE_NRF54LX)
/* The peripheral completes its count after the central's last one second
 * measurement and before the central completes its count, so that neither
 * measurement includes a duration with only one of the devices writing.
 */
#define COUNT_CENTRAL    20000U
#define COUNT_PERIPHERAL 20190U
#elif defined(CONFIG_TEST_HDT_PACKET_FORMAT_1)
/* As below, the peripheral completes its count within the time the central
 * waits after completing its count.
 */
#define COUNT_CENTRAL    20000U
#define COUNT_PERIPHERAL 20450U
#elif defined(CONFIG_USE_PHY_UPDATE_HDT)
/* Two additional PHY Update iterations, to the LE HDT PHY and back to 2M, before
 * finally staying on the LE HDT PHY.
 */
#define COUNT_CENTRAL    20000U
#define COUNT_PERIPHERAL 20600U
#elif defined(CONFIG_USE_NOTIFY) && !defined(CONFIG_USE_FULL_DUPLEX)
/* Simplex GATT Notify is one-directional: only the peripheral transmits, and
 * every notification it sends is received by the central (1:1). The two counts
 * must therefore be equal. Unlike the full-duplex paths (where the peripheral
 * count is intentionally higher), a higher peripheral count here would make the
 * central reach its target first, exit, and disconnect the peripheral before it
 * finishes. The count spans the PHY and connection update sweep and ends a few
 * seconds after the link settles at 2M, so the rate is measured at steady state
 * without a long redundant tail.
 */
#define COUNT_CENTRAL    35000U
#define COUNT_PERIPHERAL 35000U
#elif defined(CONFIG_BT_USER_PHY_UPDATE)
/* Full-duplex Write or Notify: both peers transmit independently, so the higher
 * peripheral count lets the central reach its target and disconnect first.
 */
#define COUNT_CENTRAL    17000U
#define COUNT_PERIPHERAL 17600U
#else /* !CONFIG_BT_USER_PHY_UPDATE */
/* The central's writes complete slightly fewer times than the peripheral's
 * across the connection parameter update iterations, about 1100 behind at the
 * end. The central completes its count after the peripheral has completed its
 * count and before the central's next one second measurement, so that neither
 * measurement includes a duration with only one of the devices writing.
 */
#define COUNT_CENTRAL    179100U
#define COUNT_PERIPHERAL 180000U
#endif /* !CONFIG_BT_USER_PHY_UPDATE */

/* Write Throughput calculation:
 *  Measure interval = 1 s
 *  Connection interval = 50 ms
 *  No. of connection intervals = 20
 *  Single Tx time, 2M PHY = 1064 us
 *  tIFS = 150 us
 *  Single Tx duration = 1214 us
 *  Full duplex Tx-Rx duration = 2428 us
 *  Implementation dependent event overhead = 340 us
 *  Max. incomplete PDU time = 1064 us
 *  Max. radio idle time per 1 second = (1064 + 340) * 20 = 28080 us
 *  Packets per 1 second = (1000000 - 28080) / 2428 = 400.297
 *  GATT Write data length = 244 bytes
 *  Throughput = 400 * 244 * 8 = 780800 bps
 */
#if defined(CONFIG_TEST_HDT_PACKET_FORMAT_1)
/* LE HDT PHY emulated using LE 2M PHY radio mode, 69 octet Data Length, 251
 * octet PDUs are fragmented into 69, 69, 69 and 44 octet payloads, the first
 * three in a packet format 1 packet, measured 345 packets per second.
 * Throughput = 345 * 244 * 8 = 673440 bps
 */
#define WRITE_RATE 673440 /* GATT Write bps recorded in this test */
#elif defined(CONFIG_USE_PHY_UPDATE_HDT) && defined(CONFIG_SOC_COMPATIBLE_NRF54LX)
/* LE HDT PHY using 4 Mbps radio mode, measured 550 packets per second.
 * Throughput = 550 * 244 * 8 = 1073600 bps
 */
#define WRITE_RATE 1073600 /* GATT Write bps recorded in this test */
#elif defined(CONFIG_USE_PHY_UPDATE_HDT)
/* LE HDT PHY emulated using LE 2M PHY radio mode, 251 octet PDUs are
 * fragmented into 242 and 9 octet payloads, measured 330 packets per second.
 * Throughput = 330 * 244 * 8 = 644160 bps
 */
#define WRITE_RATE 644160 /* GATT Write bps recorded in this test */
#else /* !CONFIG_USE_PHY_UPDATE_HDT */
#define WRITE_RATE 780800 /* GATT Write bps recorded in this test */
#endif /* !CONFIG_USE_PHY_UPDATE_HDT */

/* Notify Throughput calculation:
 *  Simplex (one-directional): only the peripheral transmits data PDUs; the
 *  central replies with empty PDUs. At 2M PHY with a 50 ms connection interval
 *  the measured notify throughput is ~1.37 Mbps (700 * 244 * 8 bps).
 *  Full-duplex: both peers notify simultaneously, so each direction matches the
 *  full-duplex Write rate (WRITE_RATE) since Notify and Write without Response
 *  have identical airtime.
 */
#define NOTIFY_RATE 1366400

extern uint32_t central_gatt_write(uint32_t count);
extern uint32_t peripheral_gatt_write(uint32_t count);

#define FAIL(...)					\
	do {						\
		bst_result = Failed;			\
		bs_trace_error_time_line(__VA_ARGS__);	\
	} while (0)

#define PASS(...)					\
	do {						\
		bst_result = Passed;			\
		bs_trace_info_time(1, __VA_ARGS__);	\
	} while (0)

extern enum bst_result_t bst_result;

static void test_central_main(void)
{
	uint32_t write_rate;

	write_rate = central_gatt_write(COUNT_CENTRAL);

	printk("%s: Write Rate = %u bps\n", __func__, write_rate);
#if defined(CONFIG_USE_NOTIFY) && !defined(CONFIG_USE_FULL_DUPLEX)
	if (write_rate == NOTIFY_RATE) {
		PASS("Central tests passed\n");
	} else {
		FAIL("Central tests failed\n");
	}
#else
	if (write_rate == WRITE_RATE) {
		PASS("Central tests passed\n");
	} else {
		FAIL("Central tests failed\n");
	}
#endif

	/* Give extra time for peripheral side to finish its iterations */
	k_sleep(K_SECONDS(1));

	bs_trace_silent_exit(0);
}

static void test_peripheral_main(void)
{
	uint32_t write_rate;

	write_rate = peripheral_gatt_write(COUNT_PERIPHERAL);

	printk("%s: Write Rate = %u bps\n", __func__, write_rate);
#if defined(CONFIG_USE_NOTIFY) && !defined(CONFIG_USE_FULL_DUPLEX)
	if (write_rate == NOTIFY_RATE) {
		PASS("Peripheral tests passed\n");
	} else {
		FAIL("Peripheral tests failed\n");
	}
#else
	if (write_rate == WRITE_RATE) {
		PASS("Peripheral tests passed\n");
	} else {
		FAIL("Peripheral tests failed\n");
	}
#endif
}

static void test_gatt_write_init(void)
{
	bst_ticker_set_next_tick_absolute(1500e6);
	bst_result = In_progress;
}

static void test_gatt_write_tick(bs_time_t HW_device_time)
{
	bst_result = Failed;
	bs_trace_error_line("Test GATT Write finished.\n");
}

static const struct bst_test_instance test_def[] = {
	{
		.test_id = "central",
		.test_descr = "Central GATT Write",
		.test_pre_init_f = test_gatt_write_init,
		.test_tick_f = test_gatt_write_tick,
		.test_main_f = test_central_main
	},
	{
		.test_id = "peripheral",
		.test_descr = "Peripheral GATT Write",
		.test_pre_init_f = test_gatt_write_init,
		.test_tick_f = test_gatt_write_tick,
		.test_main_f = test_peripheral_main
	},
	BSTEST_END_MARKER
};

struct bst_test_list *test_gatt_write_install(struct bst_test_list *tests)
{
	return bst_add_tests(tests, test_def);
}

bst_test_install_t test_installers[] = {
	test_gatt_write_install,
	NULL
};

int main(void)
{
	bst_main();
	return 0;
}
