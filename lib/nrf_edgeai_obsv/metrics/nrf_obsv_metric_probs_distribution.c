/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <stdint.h>
#include <string.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

#define METRIC_PROBS_DISTRIBUTION_VERSION 1

#define BIN_NUM	 CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM
#define EDGE_NUM (BIN_NUM + 1)

static struct {
	float bin_edges[EDGE_NUM];
	uint32_t counts[CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES][BIN_NUM];
} state;

/* Stable buffer returned by snapshot(). Copying live counters into this shadow
 * lets the transport iterate the matrix without racing against update() for
 * the full duration of serialization. The race window shrinks to the memcpy
 * below; see snapshot() doc comment for the residual-race disclaimer.
 */
static uint32_t shadow[CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES][BIN_NUM];

static void compute_uniform_edges(void)
{
	const float step = 1.0f / BIN_NUM;

	for (int i = 0; i < EDGE_NUM; i++) {
		state.bin_edges[i] = i * step;
	}
	state.bin_edges[BIN_NUM] = 1.0f;
}

static void probs_distribution_init(const void *cfg)
{
	memset(&state.counts, 0, sizeof(state.counts));

	if (cfg != NULL) {
		const nrf_obsv_probs_dist_cfg_t *c = cfg;

		if (c->bin_edges != NULL) {
			memcpy(state.bin_edges, c->bin_edges, sizeof(state.bin_edges));
			return;
		}
	}

	compute_uniform_edges();
}

static uint8_t find_bin(float val)
{
	for (uint8_t b = 0; b < BIN_NUM; b++) {
		if (val < state.bin_edges[b + 1]) {
			return b;
		}
	}
	return BIN_NUM - 1;
}

static void probs_distribution_update(const float *p_probs, uint8_t n)
{
	for (uint8_t i = 0; i < n; i++) {
		state.counts[i][find_bin(p_probs[i])]++;
	}
}

static void probs_distribution_snapshot(nrf_edgeai_obsv_metric_snapshot_t *out)
{
	memcpy(shadow, state.counts, sizeof(state.counts));

	out->metric_id = NRF_EDGEAI_OBSV_METRIC_ID_PROBS_DISTRIBUTION;
	out->version = METRIC_PROBS_DISTRIBUTION_VERSION;
	out->num_rows = CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES;
	out->num_cols = BIN_NUM;
	out->counts = &shadow[0][0];
}

nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_probs_distribution_get(void)
{
	static nrf_edgeai_obsv_metric_t metric = {
		.init = probs_distribution_init,
		.update = probs_distribution_update,
		.finalize = NULL,
		.snapshot = probs_distribution_snapshot,
		.p_next = NULL,
	};

	return &metric;
}
