/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <stdint.h>
#include <string.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

#define METRIC_TRANSITION_MATRIX_VERSION 1

typedef struct {
	uint32_t matrix[CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES][CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES];
	uint8_t prev;
} trans_matrix_state_t;

static trans_matrix_state_t trans_matrix_state;

/* Stable buffer returned by snapshot(). Copying live counters into this shadow
 * lets the transport iterate the matrix without racing against update() for
 * the full duration of serialization. The race window shrinks to the memcpy
 * below; see snapshot() doc comment for the residual-race disclaimer.
 */
static uint32_t shadow[CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES][CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES];

static void trans_matrix_init(const void *cfg)
{
	(void)cfg;
	memset(&trans_matrix_state, 0, sizeof(trans_matrix_state_t));
	trans_matrix_state.prev = 0xFF;
}

static void trans_matrix_update(const float *p_probs, uint8_t n)
{
	uint8_t cls = 0;
	float max_prob = p_probs[0];

	for (uint8_t i = 1; i < n; i++) {
		if (p_probs[i] > max_prob) {
			max_prob = p_probs[i];
			cls = i;
		}
	}

	if (trans_matrix_state.prev != 0xFF) {
		trans_matrix_state.matrix[trans_matrix_state.prev][cls]++;
	}

	trans_matrix_state.prev = cls;
}

static void trans_matrix_snapshot(nrf_edgeai_obsv_metric_snapshot_t *out)
{
	memcpy(shadow, trans_matrix_state.matrix, sizeof(trans_matrix_state.matrix));

	out->metric_id = NRF_EDGEAI_OBSV_METRIC_ID_TRANSITION_MATRIX;
	out->version = METRIC_TRANSITION_MATRIX_VERSION;
	out->num_rows = CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES;
	out->num_cols = CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES;
	out->counts = &shadow[0][0];
}

nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_transition_matrix_get(void)
{
	static nrf_edgeai_obsv_metric_t metric = {
		.init = trans_matrix_init,
		.update = trans_matrix_update,
		.finalize = NULL,
		.snapshot = trans_matrix_snapshot,
		.p_next = NULL,
	};

	return &metric;
}
