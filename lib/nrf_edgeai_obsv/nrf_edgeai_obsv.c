/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>

int nrf_edgeai_obsv_init(nrf_edgeai_obsv_ctx_t *p_ctx, const nrf_edgeai_obsv_model_info_t *p_model)
{
	if ((p_ctx == NULL) || (p_model == NULL)) {
		return -EINVAL;
	}

	memset(p_ctx, 0, sizeof(*p_ctx));
	p_ctx->model = *p_model;

	return 0;
}

int nrf_edgeai_obsv_reset(nrf_edgeai_obsv_ctx_t *p_ctx)
{
	if (p_ctx == NULL) {
		return -EINVAL;
	}

	p_ctx->num_inferences = 0;

	nrf_edgeai_obsv_metric_t *p_metric = p_ctx->p_metrics_list;

	while (p_metric != NULL) {
		if (p_metric->init != NULL) {
			p_metric->init(NULL);
		}
		p_metric = p_metric->p_next;
	}

	return 0;
}

int nrf_edgeai_obsv_register(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_t *p_metric,
			     const void *p_cfg)
{
	if ((p_ctx == NULL) || (p_metric == NULL)) {
		return -EINVAL;
	}

	if (p_metric->init != NULL) {
		p_metric->init(p_cfg);
	}

	p_metric->p_next = NULL;

	if (p_ctx->p_metrics_list == NULL) {
		p_ctx->p_metrics_list = p_metric;
	} else {
		nrf_edgeai_obsv_metric_t *p_tail = p_ctx->p_metrics_list;

		while (p_tail->p_next != NULL) {
			p_tail = p_tail->p_next;
		}
		p_tail->p_next = p_metric;
	}

	p_ctx->num_metrics++;

	return 0;
}

int nrf_edgeai_obsv_deregister(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_t *p_metric)
{
	if ((p_ctx == NULL) || (p_metric == NULL)) {
		return -EINVAL;
	}

	bool removed = false;

	if (p_ctx->p_metrics_list == p_metric) {
		p_ctx->p_metrics_list = p_metric->p_next;
		removed = true;
	} else if (p_ctx->p_metrics_list != NULL) {
		nrf_edgeai_obsv_metric_t *p_prev = p_ctx->p_metrics_list;

		while ((p_prev->p_next != NULL) && (p_prev->p_next != p_metric)) {
			p_prev = p_prev->p_next;
		}

		if (p_prev->p_next == p_metric) {
			p_prev->p_next = p_metric->p_next;
			removed = true;
		}
	}

	if (removed) {
		p_metric->p_next = NULL;
		p_ctx->num_metrics--;
	}

	return 0;
}

int nrf_edgeai_obsv_update(nrf_edgeai_obsv_ctx_t *p_ctx, const float *p_probs)
{
	if ((p_ctx == NULL) || (p_probs == NULL)) {
		return -EINVAL;
	}

	nrf_edgeai_obsv_metric_t *p_metric = p_ctx->p_metrics_list;
	uint8_t num_classes = p_ctx->model.num_classes;

	while (p_metric != NULL) {
		if (p_metric->update != NULL) {
			p_metric->update(p_probs, num_classes);
		}
		p_metric = p_metric->p_next;
	}

	p_ctx->num_inferences++;

	return 0;
}

int nrf_edgeai_obsv_for_each_metric(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_cb_t cb,
				    void *user)
{
	if ((p_ctx == NULL) || (cb == NULL)) {
		return -EINVAL;
	}

	nrf_edgeai_obsv_metric_t *p_metric = p_ctx->p_metrics_list;

	while (p_metric != NULL) {
		if (p_metric->finalize != NULL) {
			p_metric->finalize();
		}

		if (p_metric->snapshot != NULL) {
			nrf_edgeai_obsv_metric_snapshot_t snap;

			p_metric->snapshot(&snap);

			if (!cb(&snap, user)) {
				break;
			}
		}

		p_metric = p_metric->p_next;
	}

	return 0;
}
