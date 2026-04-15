/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <memfault/core/custom_data_recording.h>
#include <zcbor_encode.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

LOG_MODULE_REGISTER(nrf_edgeai_obsv_mflt, CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_LOG_LEVEL);

/* Expose internals to unit tests; keep them file-private otherwise. */
#ifdef CONFIG_ZTEST
#define STATIC_EXCEPT_TEST
#else
#define STATIC_EXCEPT_TEST static
#endif

#define OBSV_CDR_REASON "edgeai_observability"

/* Upper bound for one CBOR-encoded uint32 (1 header byte + 4 payload bytes).
 * zcbor picks the shortest form in practice; we always budget the max so the
 * buffer sizing stays compile-time deterministic regardless of runtime values.
 */
#define _OBSV_CBOR_U32_MAX 5

/* Fixed overhead: top map header + 3 scalar keys + model submap. Empirically
 * ~70 bytes today with the verbose top-level schema; leave headroom for
 * small schema tweaks (extra keys, longer strings) without rebuilding.
 */
#define _OBSV_BASE 96

#ifdef CONFIG_NRF_EDGEAI_OBSV_METRIC_PROBS_DISTRIBUTION
#define _OBSV_PD                                                                                   \
	(32 +                                                                                      \
	 CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES *                                                      \
		 (8 + CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM * _OBSV_CBOR_U32_MAX))
#else
#define _OBSV_PD 0
#endif

#ifdef CONFIG_NRF_EDGEAI_OBSV_METRIC_TRANSITION_MATRIX
#define _OBSV_TM                                                                                   \
	(32 + CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES *                                                 \
		      (8 + CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES * _OBSV_CBOR_U32_MAX))
#else
#define _OBSV_TM 0
#endif

#define OBSV_CDR_BUF_SIZE (_OBSV_BASE + _OBSV_PD + _OBSV_TM)

/* CBOR schema emitted by obsv_encode():
 *
 *   {
 *     "format_version": schema version,
 *     "num_inferences": ...,
 *     "model":          { "id", "num_classes", "version" },
 *     "metrics": [
 *       { "id", "v", "d": [[row0...], [row1...], ...] },
 *       ...
 *     ],
 *   }
 *
 * Top-level keys use full words because they appear exactly once per payload
 * (~30 extra bytes is negligible). Per-metric keys stay short because they
 * multiply with the number of metrics.
 */
#define OBSV_FORMAT_VERSION	 1
#define OBSV_TOP_MAP_ELEMENTS	 4
#define OBSV_MODEL_MAP_ELEMENTS	 3
#define OBSV_METRIC_MAP_ELEMENTS 3

/* Depth: top map -> metrics list -> metric map -> data list -> row list.
 * 4 backup slots cover every nested open frame with margin.
 */
#define OBSV_ENCODE_BACKUPS 4

#if defined(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT) &&                                       \
	defined(CONFIG_MEMFAULT_HTTP_PERIODIC_UPLOAD)
BUILD_ASSERT(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC <=
		     CONFIG_MEMFAULT_HTTP_PERIODIC_UPLOAD_INTERVAL_SECS,
	     "Auto-collect interval must be <= HTTP periodic upload interval "
	     "so each upload sees a fresh CDR snapshot.");
#endif

/* Serializes the producer (collect) against the Memfault packetizer drain
 * (has_cdr / read_data / mark_read), which typically run on different threads.
 */
K_MUTEX_DEFINE(obsv_lock);

STATIC_EXCEPT_TEST nrf_edgeai_obsv_ctx_t *obsv_ctx;
STATIC_EXCEPT_TEST uint8_t obsv_buf[OBSV_CDR_BUF_SIZE];
STATIC_EXCEPT_TEST uint16_t obsv_len;
STATIC_EXCEPT_TEST bool obsv_ready;

/* checkpatch STATIC_CONST_CHAR_ARRAY: the Memfault CDR API declares
 * sMemfaultCdrMetadata::mimetypes as `const char **` (see
 * memfault/core/custom_data_recording.h), so making the outer pointers const
 * here triggers -Werror=discarded-qualifiers at the assignment site below.
 * Style warning is accepted; fix would require an ugly cast.
 */
static const char *mimetypes[] = {MEMFAULT_CDR_BINARY};

/* Encodes one metric snapshot into the currently open "metrics" list.
 * Signals encoder failure back via *ok passed through the user pointer so
 * later zcbor calls short-circuit naturally.
 */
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

static size_t obsv_encode(nrf_edgeai_obsv_ctx_t *ctx, uint8_t *buf, size_t max_len)
{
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

static bool has_cdr(sMemfaultCdrMetadata *metadata)
{
	k_mutex_lock(&obsv_lock, K_FOREVER);

	if (!obsv_ready) {
		k_mutex_unlock(&obsv_lock);
		LOG_DBG("has_cdr: nothing staged");
		return false;
	}

	*metadata = (sMemfaultCdrMetadata){
		.start_time.type = kMemfaultCurrentTimeType_Unknown,
		.mimetypes = mimetypes,
		.num_mimetypes = ARRAY_SIZE(mimetypes),
		.data_size_bytes = obsv_len,
		.duration_ms = 0,
		.collection_reason = OBSV_CDR_REASON,
	};

	LOG_DBG("has_cdr: %u bytes ready", obsv_len);

	k_mutex_unlock(&obsv_lock);
	return true;
}

static bool read_data(uint32_t offset, void *data, size_t data_len)
{
	k_mutex_lock(&obsv_lock, K_FOREVER);

	if (offset + data_len > obsv_len) {
		k_mutex_unlock(&obsv_lock);
		LOG_WRN("read_data out of range: off=%u len=%u staged=%u", offset,
			(unsigned int)data_len, obsv_len);
		return false;
	}

	memcpy(data, obsv_buf + offset, data_len);

	LOG_DBG("read_data: off=%u len=%u", offset, (unsigned int)data_len);

	k_mutex_unlock(&obsv_lock);
	return true;
}

static void mark_read(void)
{
	k_mutex_lock(&obsv_lock, K_FOREVER);
	obsv_ready = false;
	k_mutex_unlock(&obsv_lock);
	LOG_INF("CDR drained by packetizer");
}

STATIC_EXCEPT_TEST const sMemfaultCdrSourceImpl obsv_cdr_source = {
	.has_cdr_cb = has_cdr,
	.read_data_cb = read_data,
	.mark_cdr_read_cb = mark_read,
};

#if defined(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT)
static void auto_collect_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(auto_collect_work, auto_collect_work_handler);

static void auto_collect_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	(void)nrf_edgeai_obsv_memfault_collect();

	(void)k_work_reschedule(
		&auto_collect_work,
		K_SECONDS(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC));
}
#endif

int nrf_edgeai_obsv_memfault_init(nrf_edgeai_obsv_ctx_t *p_ctx)
{
	if (p_ctx == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&obsv_lock, K_FOREVER);
	obsv_ctx = p_ctx;
	k_mutex_unlock(&obsv_lock);

	memfault_cdr_register_source(&obsv_cdr_source);

#if defined(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT)
	(void)k_work_reschedule(
		&auto_collect_work,
		K_SECONDS(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC));
#endif

	return 0;
}

int nrf_edgeai_obsv_memfault_collect(void)
{
	k_mutex_lock(&obsv_lock, K_FOREVER);

	if (obsv_ctx == NULL) {
		k_mutex_unlock(&obsv_lock);
		LOG_ERR("collect: not initialized");
		return -EINVAL;
	}

	size_t len = obsv_encode(obsv_ctx, obsv_buf, sizeof(obsv_buf));

	if (len == 0 || len > UINT16_MAX) {
		k_mutex_unlock(&obsv_lock);
		LOG_ERR("collect: CBOR encode failed (len=%zu)", len);
		return -ENODATA;
	}

	obsv_len = (uint16_t)len;

	obsv_ready = true;

	LOG_INF("CDR staged: %u bytes", obsv_len);
	LOG_HEXDUMP_DBG(obsv_buf, obsv_len, "payload");

	k_mutex_unlock(&obsv_lock);
	return 0;
}
