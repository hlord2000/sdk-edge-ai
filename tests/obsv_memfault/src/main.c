/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include <memfault/core/custom_data_recording.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>

#include "decode.h"
#include "cddl_decode.h"

extern nrf_edgeai_obsv_mflt_staging_t nrf_edgeai_obsv_mflt_staging;
extern struct k_mutex obsv_mflt_lock;
extern const sMemfaultCdrSourceImpl obsv_cdr_source;

static void reset_obsv_mflt_staging(nrf_edgeai_obsv_mflt_staging_t *s)
{
	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);
	s->ctx = NULL;
	s->len = 0U;
	s->ready = false;
	s->staged_duration_ms = 0U;
	s->last_collect_ms = 0U;
	k_mutex_unlock(&obsv_mflt_lock);
}

static nrf_edgeai_obsv_ctx_t ctx;

static const nrf_edgeai_obsv_model_info_t test_model = {
	.model_id = 1,
	.num_classes = TEST_NUM_CLASSES,
	.version = 1,
};

static void setup_ctx_with_metrics(void)
{
	nrf_edgeai_obsv_init(&ctx, &test_model);

	nrf_edgeai_obsv_metric_t *pd = nrf_edgeai_obsv_metric_probs_distribution_get();
	nrf_edgeai_obsv_metric_t *tm = nrf_edgeai_obsv_metric_transition_matrix_get();

	nrf_edgeai_obsv_register(&ctx, pd, NULL);
	nrf_edgeai_obsv_register(&ctx, tm, NULL);

	const float probs[TEST_NUM_CLASSES] = {0.8f, 0.1f, 0.05f, 0.05f};

	nrf_edgeai_obsv_update(&ctx, probs);
}

static void before_each(void *data)
{
	ARG_UNUSED(data);

	reset_obsv_mflt_staging(&nrf_edgeai_obsv_mflt_staging);
	memset(&ctx, 0, sizeof(ctx));
}

ZTEST_SUITE(obsv_memfault, NULL, NULL, before_each, NULL, NULL);

/* ---------- Unhappy paths ---------- */

ZTEST(obsv_memfault, test_init_null_returns_einval)
{
	zassert_equal(nrf_edgeai_obsv_memfault_init(NULL), -EINVAL);
}

ZTEST(obsv_memfault, test_collect_before_init_returns_einval)
{
	zassert_equal(nrf_edgeai_obsv_memfault_collect(), -EINVAL);
}

ZTEST(obsv_memfault, test_has_cdr_before_collect_returns_false)
{
	sMemfaultCdrMetadata md;

	zassert_false(obsv_cdr_source.has_cdr_cb(&md));
}

ZTEST(obsv_memfault, test_read_before_collect_returns_false)
{
	uint8_t buf[4];

	zassert_false(obsv_cdr_source.read_data_cb(0, buf, sizeof(buf)));
}

ZTEST(obsv_memfault, test_read_out_of_bounds_returns_false)
{
	setup_ctx_with_metrics();
	zassert_equal(nrf_edgeai_obsv_memfault_init(&ctx), 0);
	zassert_equal(nrf_edgeai_obsv_memfault_collect(), 0);

	sMemfaultCdrMetadata md;

	zassert_true(obsv_cdr_source.has_cdr_cb(&md));

	uint8_t buf[1];

	zassert_false(obsv_cdr_source.read_data_cb(md.data_size_bytes, buf, 1));
	zassert_false(obsv_cdr_source.read_data_cb(0, buf, md.data_size_bytes + 1));
}

ZTEST(obsv_memfault, test_has_cdr_after_mark_read_returns_false)
{
	setup_ctx_with_metrics();
	zassert_equal(nrf_edgeai_obsv_memfault_init(&ctx), 0);
	zassert_equal(nrf_edgeai_obsv_memfault_collect(), 0);

	sMemfaultCdrMetadata md;

	obsv_cdr_source.mark_cdr_read_cb();
	zassert_false(obsv_cdr_source.has_cdr_cb(&md));
}

/* ---------- Happy path ---------- */

ZTEST(obsv_memfault, test_init_and_collect_exposes_payload)
{
	setup_ctx_with_metrics();

	zassert_equal(nrf_edgeai_obsv_memfault_init(&ctx), 0, "init failed");
	zassert_equal(nrf_edgeai_obsv_memfault_collect(), 0, "collect failed");

	sMemfaultCdrMetadata md = {0};

	zassert_true(obsv_cdr_source.has_cdr_cb(&md));
	zassert_true(md.data_size_bytes > 0);
	zassert_equal(md.num_mimetypes, 1);
	zassert_not_null(md.collection_reason);
	zassert_equal(md.start_time.type, kMemfaultCurrentTimeType_Unknown);

	uint8_t read_buf[512];

	zassert_true(md.data_size_bytes <= sizeof(read_buf));
	zassert_true(obsv_cdr_source.read_data_cb(0, read_buf, md.data_size_bytes));

	/* The payload is an opaque CBOR blob from Memfault's perspective.
	 * Decode it here to make sure the transport encodes a valid document
	 * matching the agreed schema.
	 */
	struct test_decoded dec;

	zassert_true(test_decode_payload(read_buf, md.data_size_bytes, &dec),
		     "CBOR decode failed on CDR payload");
	zassert_equal(dec.format_version, 1, "format version");
	zassert_equal(dec.num_inferences, 1, "inference count");
	zassert_equal(dec.model.id, test_model.model_id);
	zassert_equal(dec.model.num_classes, test_model.num_classes);
	zassert_equal(dec.model.version, test_model.version);
	zassert_equal(dec.num_metrics, 2, "both metrics must be present");
	zassert_true(dec.has_probs_distribution);
	zassert_true(dec.has_transition_matrix);

	/* Partial reads handed out by the packetizer must match the same
	 * bytes as the full read at matching offsets.
	 */
	uint8_t partial[4];

	zassert_true(obsv_cdr_source.read_data_cb(2, partial, sizeof(partial)));
	zassert_mem_equal(partial, read_buf + 2, sizeof(partial));

	obsv_cdr_source.mark_cdr_read_cb();
	zassert_false(obsv_cdr_source.has_cdr_cb(&md));
}

/* ---------- CDDL schema conformance ----------
 *
 * Guards against silent drift between the hand-written encoder in
 * nrf_edgeai_obsv_encode.c and the authoritative schema in obsv.cddl.
 * The decoder below is regenerated from obsv.cddl at configure time (see
 * CMakeLists.txt); any encoder-side change that is not mirrored in the
 * CDDL (extra/missing key, wrong type, wrong nesting) will fail here.
 */
ZTEST(obsv_memfault, test_encoder_conforms_to_cddl_schema)
{
	setup_ctx_with_metrics();

	zassert_equal(nrf_edgeai_obsv_memfault_init(&ctx), 0);
	zassert_equal(nrf_edgeai_obsv_memfault_collect(), 0);

	sMemfaultCdrMetadata md = {0};

	zassert_true(obsv_cdr_source.has_cdr_cb(&md));

	uint8_t read_buf[512];

	zassert_true(md.data_size_bytes <= sizeof(read_buf));
	zassert_true(obsv_cdr_source.read_data_cb(0, read_buf, md.data_size_bytes));

	/* The generated struct is large (nested per-cell uint arrays scaled by
	 * --default-max-qty). Keep it off the ztest stack.
	 */
	static struct obsv_payload cddl_decoded;
	size_t consumed = 0;

	int rc = cbor_decode_obsv_payload(read_buf, md.data_size_bytes, &cddl_decoded, &consumed);

	zassert_equal(rc, 0, "encoder emitted bytes that do not conform to obsv.cddl (rc=%d)", rc);
	zassert_equal(consumed, md.data_size_bytes,
		      "trailing garbage after schema-valid payload (consumed=%zu, total=%u)",
		      consumed, md.data_size_bytes);

	/* Sanity-check that the generated decoder populated the fields we care
	 * about, not just that the byte stream was syntactically valid CBOR.
	 */
	zassert_equal(cddl_decoded.obsv_payload_format_version, 1);
	zassert_equal(cddl_decoded.obsv_payload_num_inferences, 1);
	zassert_equal(cddl_decoded.obsv_payload_metrics_obsv_metric_m_count, 2);
}
