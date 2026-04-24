/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <zcbor_decode.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

#include "decode.h"

/* Decoder depth budget mirrors the encoder:
 *   top map -> model map -> metrics list -> per-metric map -> payload list -> row list
 * i.e. 6 nested open frames. Give zcbor 8 backups for margin.
 */
#define DECODE_BACKUPS 8

static bool decode_model(zcbor_state_t *zs, struct test_decoded *out)
{
	bool ok = zcbor_map_start_decode(zs);

	ok = ok && zcbor_tstr_expect_lit(zs, "id");
	ok = ok && zcbor_uint32_decode(zs, &out->model.id);
	ok = ok && zcbor_tstr_expect_lit(zs, "num_classes");
	ok = ok && zcbor_uint32_decode(zs, &out->model.num_classes);
	ok = ok && zcbor_tstr_expect_lit(zs, "version");
	ok = ok && zcbor_uint32_decode(zs, &out->model.version);
	ok = ok && zcbor_map_end_decode(zs);

	return ok;
}

static bool decode_probs_distribution_payload(zcbor_state_t *zs, struct test_decoded *out)
{
	bool ok = zcbor_list_start_decode(zs);

	for (uint8_t c = 0; ok && c < TEST_NUM_CLASSES; c++) {
		ok = zcbor_list_start_decode(zs);
		for (uint8_t b = 0; ok && b < TEST_NUM_BINS; b++) {
			ok = zcbor_uint32_decode(zs, &out->probs_distribution.dist[c][b]);
		}
		ok = ok && zcbor_list_end_decode(zs);
	}

	ok = ok && zcbor_list_end_decode(zs);
	return ok;
}

static bool decode_transition_matrix_payload(zcbor_state_t *zs, struct test_decoded *out)
{
	bool ok = zcbor_list_start_decode(zs);

	for (uint8_t i = 0; ok && i < TEST_NUM_CLASSES; i++) {
		ok = zcbor_list_start_decode(zs);
		for (uint8_t j = 0; ok && j < TEST_NUM_CLASSES; j++) {
			ok = zcbor_uint32_decode(zs, &out->transition_matrix.matrix[i][j]);
		}
		ok = ok && zcbor_list_end_decode(zs);
	}

	ok = ok && zcbor_list_end_decode(zs);
	return ok;
}

static bool decode_one_metric(zcbor_state_t *zs, struct test_decoded *out)
{
	uint32_t id;
	uint32_t ver;

	bool ok = zcbor_map_start_decode(zs);

	ok = ok && zcbor_tstr_expect_lit(zs, "id");
	ok = ok && zcbor_uint32_decode(zs, &id);
	ok = ok && zcbor_tstr_expect_lit(zs, "v");
	ok = ok && zcbor_uint32_decode(zs, &ver);
	ok = ok && zcbor_tstr_expect_lit(zs, "d");

	if (!ok) {
		return false;
	}

	switch (id) {
	case NRF_EDGEAI_OBSV_METRIC_ID_PROBS_DISTRIBUTION:
		out->probs_distribution.id = id;
		out->probs_distribution.v = ver;
		out->has_probs_distribution = true;
		ok = decode_probs_distribution_payload(zs, out);
		break;
	case NRF_EDGEAI_OBSV_METRIC_ID_TRANSITION_MATRIX:
		out->transition_matrix.id = id;
		out->transition_matrix.v = ver;
		out->has_transition_matrix = true;
		ok = decode_transition_matrix_payload(zs, out);
		break;
	default:
		ok = false;
		break;
	}

	ok = ok && zcbor_map_end_decode(zs);
	return ok;
}

bool test_decode_payload(const uint8_t *buf, size_t len, struct test_decoded *out)
{
	if (buf == NULL || out == NULL || len == 0) {
		return false;
	}

	memset(out, 0, sizeof(*out));

	ZCBOR_STATE_D(zs, DECODE_BACKUPS, buf, len, 1, 0);

	bool ok = zcbor_map_start_decode(zs);

	ok = ok && zcbor_tstr_expect_lit(zs, "format_version");
	ok = ok && zcbor_uint32_decode(zs, &out->format_version);
	ok = ok && zcbor_tstr_expect_lit(zs, "num_inferences");
	ok = ok && zcbor_uint32_decode(zs, &out->num_inferences);
	ok = ok && zcbor_tstr_expect_lit(zs, "model");
	ok = ok && decode_model(zs, out);
	ok = ok && zcbor_tstr_expect_lit(zs, "metrics");
	ok = ok && zcbor_list_start_decode(zs);

	while (ok && !zcbor_array_at_end(zs)) {
		ok = decode_one_metric(zs, out);
		if (ok) {
			out->num_metrics++;
		}
	}

	ok = ok && zcbor_list_end_decode(zs);
	ok = ok && zcbor_map_end_decode(zs);

	return ok;
}
