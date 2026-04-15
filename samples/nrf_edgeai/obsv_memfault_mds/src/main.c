/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

/**
 * @file main.c
 * @brief nRF Edge AI Observability over Memfault MDS sample.
 *
 * Feeds a 4-class synthetic probability stream into the Edge AI observability
 * library, lets the Memfault CDR glue snapshot it every 60 s, and exposes
 * the Memfault Diagnostic Service (MDS) over BLE so a phone / gateway can
 * drain the payload into a Memfault project.
 *
 * No real model runs here - the focus is on the observability pipeline and the
 * on-device Memfault plumbing.
 */

#include <stddef.h>
#include <stdint.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/util.h>

#include <bluetooth/services/mds.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

LOG_MODULE_REGISTER(stats_mds_sample, LOG_LEVEL_DBG);

#define DEVICE_NAME	CONFIG_BT_DEVICE_NAME
#define DEVICE_NAME_LEN (sizeof(DEVICE_NAME) - 1)

#define NUM_CLASSES	     4
#define SAMPLE_MODEL_ID	     0x5354 /* "ST" for SynTh. */
#define SAMPLE_MODEL_VERSION 1

BUILD_ASSERT(NUM_CLASSES <= CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES,
	     "Sample class count exceeds observability library limit");

/* Observability context + registered metrics. Owned by this file so the sample
 * can keep pushing synthetic probabilities without caring about Memfault
 * internals - the auto-collect worker does the snapshot + CDR staging.
 */
static nrf_edgeai_obsv_ctx_t obsv_ctx;

/* MDS advertising. UUID128_ALL advertising data lets the Memfault phone app
 * and gateway discover the device without a scan filter on the name.
 */
static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_MDS_VAL),
};

static const struct bt_data sd[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, DEVICE_NAME, DEVICE_NAME_LEN),
};

static struct bt_conn *mds_conn;
static struct k_work adv_work;

static void inference_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(inference_work, inference_work_handler);

/* -------- Synthetic 4-class data generator --------
 *
 * Produces a probability vector where one "dominant" class carries a high
 * mass (~0.70) and the remaining mass is split across the other classes
 * with small random perturbations. The dominant class rotates through
 * 0 -> 1 -> 2 -> 3 every CONFIG_NRF_EDGEAI_OBSV_SAMPLE_ROTATION_PERIOD_SEC
 * seconds so downstream sees a non-trivial transition matrix and
 * per-class probability distributions.
 */
static void synth_generate(float probs[NUM_CLASSES])
{
	const uint32_t rot_period_ms = CONFIG_NRF_EDGEAI_OBSV_SAMPLE_ROTATION_PERIOD_SEC * 1000U;
	const uint32_t now_ms = k_uptime_get_32();
	const uint8_t dominant = (now_ms / rot_period_ms) % NUM_CLASSES;

	const float dominant_prob = 0.70f;
	const float other_prob = (1.0f - dominant_prob) / (NUM_CLASSES - 1);

	/* Use a tiny deterministic LCG for jitter. We don't need cryptographic
	 * quality here and avoiding the Zephyr RNG subsystem keeps the sample
	 * self-contained.
	 */
	static uint32_t lcg_state = 0xA5A5A5A5u;
	const float jitter_span = 0.10f;

	float sum = 0.0f;

	for (uint8_t i = 0; i < NUM_CLASSES; i++) {
		lcg_state = lcg_state * 1664525u + 1013904223u;
		uint32_t r = lcg_state >> 8;
		float jitter = ((float)(r % 1001) / 1000.0f - 0.5f) * jitter_span;

		probs[i] = (i == dominant ? dominant_prob : other_prob) + jitter;
		if (probs[i] < 0.0f) {
			probs[i] = 0.0f;
		}
		sum += probs[i];
	}

	/* Renormalize to keep the observability metrics semantically meaningful
	 * (sum(probs) == 1). A zero-sum is impossible here because the
	 * dominant class baseline is well above the jitter span.
	 */
	for (uint8_t i = 0; i < NUM_CLASSES; i++) {
		probs[i] /= sum;
	}
}

static void inference_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	static uint32_t tick;

	float probs[NUM_CLASSES];

	synth_generate(probs);

	int err = nrf_edgeai_obsv_update(&obsv_ctx, probs);

	if (err) {
		LOG_WRN("observability update failed: %d", err);
	}

	/* Log every 5th tick so UART is not spammed while still showing the
	 * dominant-class rotation and rough probability magnitudes.
	 */
	if ((tick++ % 5) == 0) {
		const uint32_t rot_period_ms =
			CONFIG_NRF_EDGEAI_OBSV_SAMPLE_ROTATION_PERIOD_SEC * 1000U;
		const uint8_t dominant = (k_uptime_get_32() / rot_period_ms) % NUM_CLASSES;

		LOG_DBG("synth tick %u dom=%u probs=[%d, %d, %d, %d]%% ", tick, dominant,
			(int)(probs[0] * 100), (int)(probs[1] * 100), (int)(probs[2] * 100),
			(int)(probs[3] * 100));
	}

	(void)k_work_reschedule(&inference_work,
				K_MSEC(CONFIG_NRF_EDGEAI_OBSV_SAMPLE_INFERENCE_PERIOD_MS));
}

/* -------- Bluetooth + MDS plumbing --------
 *
 * Cribbed from samples/bluetooth/peripheral_mds. MDS requires an encrypted
 * link before the phone is granted access to diagnostic data.
 */
static void adv_work_handler(struct k_work *work)
{
	int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_2, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

	if (err) {
		LOG_ERR("Advertising failed to start (err %d)", err);
		return;
	}

	LOG_INF("Advertising successfully started");
}

static void advertising_start(void)
{
	k_work_submit(&adv_work);
}

static void connected(struct bt_conn *conn, uint8_t conn_err)
{
	if (conn_err) {
		LOG_ERR("Connection failed, err 0x%02x", conn_err);
		return;
	}

	LOG_INF("Connected");
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	LOG_INF("Disconnected, reason 0x%02x", reason);

	if (conn == mds_conn) {
		mds_conn = NULL;
	}
}

static void recycled_cb(void)
{
	advertising_start();
}

static void security_changed(struct bt_conn *conn, bt_security_t level, enum bt_security_err err)
{
	if (err) {
		LOG_WRN("Security failed: level %u err %d", level, err);
		return;
	}

	LOG_INF("Security changed: level %u", level);

	if (level >= BT_SECURITY_L2 && !mds_conn) {
		mds_conn = conn;
	}
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
	.connected = connected,
	.disconnected = disconnected,
	.security_changed = security_changed,
	.recycled = recycled_cb,
};

static bool mds_access_enable(struct bt_conn *conn)
{
	return mds_conn && (conn == mds_conn);
}

static const struct bt_mds_cb mds_cb = {
	.access_enable = mds_access_enable,
};

static int bt_setup(void)
{
	int err;

	err = bt_mds_cb_register(&mds_cb);
	if (err) {
		LOG_ERR("MDS callback registration failed (err %d)", err);
		return err;
	}

	err = bt_enable(NULL);
	if (err) {
		LOG_ERR("Bluetooth init failed (err %d)", err);
		return err;
	}

	if (IS_ENABLED(CONFIG_SETTINGS)) {
		err = settings_load();
		if (err) {
			LOG_ERR("Failed to load settings (err %d)", err);
			return err;
		}
	}

	k_work_init(&adv_work, adv_work_handler);
	advertising_start();

	return 0;
}

int main(void)
{
	const nrf_edgeai_obsv_model_info_t model = {
		.model_id = SAMPLE_MODEL_ID,
		.num_classes = NUM_CLASSES,
		.version = SAMPLE_MODEL_VERSION,
	};
	int err;

	LOG_INF("Starting nRF Edge AI Observability over Memfault MDS sample");

	err = nrf_edgeai_obsv_init(&obsv_ctx, &model);
	if (err) {
		LOG_ERR("observability init failed: %d", err);
		return 0;
	}

	err = nrf_edgeai_obsv_register(&obsv_ctx, nrf_edgeai_obsv_metric_probs_distribution(),
				       NULL);
	if (err) {
		LOG_ERR("probs distribution register failed: %d", err);
		return 0;
	}

	err = nrf_edgeai_obsv_register(&obsv_ctx, nrf_edgeai_obsv_metric_transition_matrix(), NULL);
	if (err) {
		LOG_ERR("transition matrix register failed: %d", err);
		return 0;
	}

	err = nrf_edgeai_obsv_memfault_init(&obsv_ctx);
	if (err) {
		LOG_ERR("observability memfault init failed: %d", err);
		return 0;
	}

	err = bt_setup();
	if (err) {
		return 0;
	}

	LOG_INF("Bluetooth initialized");

	/* Kick the synthetic inference loop. The Memfault CDR glue refreshes
	 * its snapshot independently every
	 * CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC seconds.
	 */
	(void)k_work_reschedule(&inference_work,
				K_MSEC(CONFIG_NRF_EDGEAI_OBSV_SAMPLE_INFERENCE_PERIOD_MS));

	return 0;
}
