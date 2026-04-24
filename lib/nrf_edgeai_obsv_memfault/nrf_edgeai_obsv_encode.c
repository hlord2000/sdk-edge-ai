/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <stdbool.h>

#include <zcbor_encode.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_encode.h>

/* CBOR schema is defined authoritatively in obsv.cddl (alongside the Memfault glue). */

#define OBSV_FORMAT_VERSION	 1
#define OBSV_TOP_MAP_ELEMENTS	 4
#define OBSV_MODEL_MAP_ELEMENTS	 3
#define OBSV_METRIC_MAP_ELEMENTS 3

/* Depth: top map -> metrics list -> metric map -> data list -> row list. */
#define OBSV_ENCODE_BACKUPS 4

struct encode_ctx {
	zcbor_state_t *zs;
	bool ok;
};

static bool encode_metric(const nrf_edgeai_obsv_metric_snapshot_t *snap, void *user)
{
	struct encode_ctx *ec = user;
	zcbor_state_t *zs = ec->zs;
	bool ok = ec->ok;

	ok = ok && zcbor_map_start_encode(zs, OBSV_METRIC_MAP_ELEMENTS);
	ok = ok && zcbor_tstr_put_lit(zs, "id");
	ok = ok && zcbor_uint32_put(zs, snap->metric_id);
	ok = ok && zcbor_tstr_put_lit(zs, "v");
	ok = ok && zcbor_uint32_put(zs, snap->version);
	ok = ok && zcbor_tstr_put_lit(zs, "d");

	ok = ok && zcbor_list_start_encode(zs, snap->num_rows);
	for (uint16_t r = 0; ok && r < snap->num_rows; r++) {
		ok = zcbor_list_start_encode(zs, snap->num_cols);
		for (uint16_t c = 0; ok && c < snap->num_cols; c++) {
			ok = zcbor_uint32_put(zs, snap->counts[r * snap->num_cols + c]);
		}
		ok = ok && zcbor_list_end_encode(zs, snap->num_cols);
	}
	ok = ok && zcbor_list_end_encode(zs, snap->num_rows);
	ok = ok && zcbor_map_end_encode(zs, OBSV_METRIC_MAP_ELEMENTS);

	ec->ok = ok;
	return ok;
}

size_t nrf_edgeai_obsv_encode(nrf_edgeai_obsv_ctx_t *ctx, uint8_t *buf, size_t max_len)
{
	if (ctx == NULL || buf == NULL || max_len == 0U) {
		return 0;
	}

	ZCBOR_STATE_E(zs, OBSV_ENCODE_BACKUPS, buf, max_len, 0);

	bool ok = zcbor_map_start_encode(zs, OBSV_TOP_MAP_ELEMENTS);

	ok = ok && zcbor_tstr_put_lit(zs, "format_version");
	ok = ok && zcbor_uint32_put(zs, OBSV_FORMAT_VERSION);

	ok = ok && zcbor_tstr_put_lit(zs, "num_inferences");
	ok = ok && zcbor_uint32_put(zs, ctx->num_inferences);

	ok = ok && zcbor_tstr_put_lit(zs, "model");
	ok = ok && zcbor_map_start_encode(zs, OBSV_MODEL_MAP_ELEMENTS);
	ok = ok && zcbor_tstr_put_lit(zs, "id");
	ok = ok && zcbor_uint32_put(zs, ctx->model.model_id);
	ok = ok && zcbor_tstr_put_lit(zs, "num_classes");
	ok = ok && zcbor_uint32_put(zs, ctx->model.num_classes);
	ok = ok && zcbor_tstr_put_lit(zs, "version");
	ok = ok && zcbor_uint32_put(zs, ctx->model.version);
	ok = ok && zcbor_map_end_encode(zs, OBSV_MODEL_MAP_ELEMENTS);

	ok = ok && zcbor_tstr_put_lit(zs, "metrics");
	ok = ok && zcbor_list_start_encode(zs, ctx->num_metrics);

	if (ok) {
		struct encode_ctx ec = {.zs = zs, .ok = true};

		(void)nrf_edgeai_obsv_for_each_metric(ctx, encode_metric, &ec);
		ok = ec.ok;
	}

	ok = ok && zcbor_list_end_encode(zs, ctx->num_metrics);
	ok = ok && zcbor_map_end_encode(zs, OBSV_TOP_MAP_ELEMENTS);

	if (!ok) {
		return 0;
	}

	return (size_t)(zs->payload - buf);
}
