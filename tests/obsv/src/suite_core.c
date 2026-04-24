/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "common.h"

static nrf_edgeai_obsv_ctx_t ctx;

static const nrf_edgeai_obsv_model_info_t test_model = {
	.model_id = TEST_MODEL_ID,
	.num_classes = TEST_NUM_CLASSES,
	.version = TEST_MODEL_VERSION,
};

static void core_before(void *fixture)
{
	ARG_UNUSED(fixture);
	memset(&ctx, 0, sizeof(ctx));
	nrf_edgeai_obsv_init(&ctx, &test_model);
}

ZTEST_SUITE(obsv_core, NULL, NULL, core_before, NULL, NULL);

ZTEST(obsv_core, test_init_copies_model)
{
	zassert_equal(ctx.model.model_id, TEST_MODEL_ID);
	zassert_equal(ctx.model.num_classes, TEST_NUM_CLASSES);
	zassert_equal(ctx.model.version, TEST_MODEL_VERSION);
}

ZTEST(obsv_core, test_init_zeroes_state)
{
	zassert_is_null(ctx.p_metrics_list);
	zassert_equal(ctx.num_inferences, 0);
	zassert_equal(ctx.num_metrics, 0);
}

ZTEST(obsv_core, test_init_null_ctx)
{
	int rc = nrf_edgeai_obsv_init(NULL, &test_model);

	zassert_true(rc < 0, "expected error on NULL ctx");
}

ZTEST(obsv_core, test_init_null_model)
{
	nrf_edgeai_obsv_ctx_t local;
	int rc = nrf_edgeai_obsv_init(&local, NULL);

	zassert_true(rc < 0, "expected error on NULL model");
}

ZTEST(obsv_core, test_register_single_metric)
{
	nrf_edgeai_obsv_metric_t *m = nrf_edgeai_obsv_metric_probs_distribution_get();
	int rc = nrf_edgeai_obsv_register(&ctx, m, NULL);

	zassert_equal(rc, 0);
	zassert_equal(ctx.num_metrics, 1);
	zassert_equal_ptr(ctx.p_metrics_list, m);
}

ZTEST(obsv_core, test_register_two_metrics)
{
	nrf_edgeai_obsv_metric_t *m1 = nrf_edgeai_obsv_metric_probs_distribution_get();
	nrf_edgeai_obsv_metric_t *m2 = nrf_edgeai_obsv_metric_transition_matrix_get();

	nrf_edgeai_obsv_register(&ctx, m1, NULL);
	nrf_edgeai_obsv_register(&ctx, m2, NULL);

	zassert_equal(ctx.num_metrics, 2);
	zassert_equal_ptr(ctx.p_metrics_list, m1);
	zassert_equal_ptr(m1->p_next, m2);
	zassert_is_null(m2->p_next);
}

ZTEST(obsv_core, test_register_null_params)
{
	nrf_edgeai_obsv_metric_t *m = nrf_edgeai_obsv_metric_probs_distribution_get();

	zassert_true(nrf_edgeai_obsv_register(NULL, m, NULL) < 0);
	zassert_true(nrf_edgeai_obsv_register(&ctx, NULL, NULL) < 0);
}

ZTEST(obsv_core, test_deregister_head)
{
	nrf_edgeai_obsv_metric_t *m1 = nrf_edgeai_obsv_metric_probs_distribution_get();
	nrf_edgeai_obsv_metric_t *m2 = nrf_edgeai_obsv_metric_transition_matrix_get();

	nrf_edgeai_obsv_register(&ctx, m1, NULL);
	nrf_edgeai_obsv_register(&ctx, m2, NULL);
	nrf_edgeai_obsv_deregister(&ctx, m1);

	zassert_equal(ctx.num_metrics, 1);
	zassert_equal_ptr(ctx.p_metrics_list, m2);
	zassert_is_null(m1->p_next);
}

ZTEST(obsv_core, test_deregister_tail)
{
	nrf_edgeai_obsv_metric_t *m1 = nrf_edgeai_obsv_metric_probs_distribution_get();
	nrf_edgeai_obsv_metric_t *m2 = nrf_edgeai_obsv_metric_transition_matrix_get();

	nrf_edgeai_obsv_register(&ctx, m1, NULL);
	nrf_edgeai_obsv_register(&ctx, m2, NULL);
	nrf_edgeai_obsv_deregister(&ctx, m2);

	zassert_equal(ctx.num_metrics, 1);
	zassert_equal_ptr(ctx.p_metrics_list, m1);
	zassert_is_null(m1->p_next);
}

ZTEST(obsv_core, test_deregister_absent_is_noop)
{
	nrf_edgeai_obsv_metric_t *m1 = nrf_edgeai_obsv_metric_probs_distribution_get();
	nrf_edgeai_obsv_metric_t *m2 = nrf_edgeai_obsv_metric_transition_matrix_get();

	nrf_edgeai_obsv_register(&ctx, m1, NULL);
	nrf_edgeai_obsv_deregister(&ctx, m2);

	zassert_equal(ctx.num_metrics, 1);
	zassert_equal_ptr(ctx.p_metrics_list, m1);
}

ZTEST(obsv_core, test_update_increments_counter)
{
	nrf_edgeai_obsv_metric_t *m = nrf_edgeai_obsv_metric_probs_distribution_get();

	nrf_edgeai_obsv_register(&ctx, m, NULL);

	const float probs[TEST_NUM_CLASSES] = {0.25f, 0.25f, 0.25f, 0.25f};

	nrf_edgeai_obsv_update(&ctx, probs);
	nrf_edgeai_obsv_update(&ctx, probs);
	nrf_edgeai_obsv_update(&ctx, probs);

	zassert_equal(ctx.num_inferences, 3);
}

ZTEST(obsv_core, test_update_null_params)
{
	const float probs[TEST_NUM_CLASSES] = {0.25f, 0.25f, 0.25f, 0.25f};

	zassert_true(nrf_edgeai_obsv_update(NULL, probs) < 0);
	zassert_true(nrf_edgeai_obsv_update(&ctx, NULL) < 0);
}

ZTEST(obsv_core, test_reset_clears_inferences)
{
	nrf_edgeai_obsv_metric_t *m = nrf_edgeai_obsv_metric_probs_distribution_get();

	nrf_edgeai_obsv_register(&ctx, m, NULL);

	const float probs[TEST_NUM_CLASSES] = {1.0f, 0.0f, 0.0f, 0.0f};

	nrf_edgeai_obsv_update(&ctx, probs);
	nrf_edgeai_obsv_reset(&ctx);

	zassert_equal(ctx.num_inferences, 0);
	zassert_equal(ctx.num_metrics, 1, "reset must keep metrics");
	zassert_equal(ctx.model.model_id, TEST_MODEL_ID, "reset must keep model");
}
