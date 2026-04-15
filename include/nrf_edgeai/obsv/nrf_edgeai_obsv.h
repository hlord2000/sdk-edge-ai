/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_H
#define NRF_EDGEAI_OBSV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv_metrics.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Static model metadata included in observability snapshots.
 */
typedef struct nrf_edgeai_obsv_model_info_s {
	/** @brief Application-defined model identifier. */
	uint16_t model_id;
	/** @brief Number of model output classes. */
	uint8_t num_classes;
	/** @brief Model version identifier. */
	uint32_t version;
} nrf_edgeai_obsv_model_info_t;

/**
 * @brief Runtime observability context.
 *
 * Holds model metadata, registered metric list, and accumulated counters.
 */
typedef struct {
	/** @brief Model metadata copied during initialization. */
	nrf_edgeai_obsv_model_info_t model;
	/** @brief Head of registered metrics singly linked list. */
	nrf_edgeai_obsv_metric_t *p_metrics_list;
	/** @brief Total number of processed inferences. */
	uint16_t num_inferences;
	/** @brief Total number of registered metrics. */
	uint8_t num_metrics;
} nrf_edgeai_obsv_ctx_t;

/**
 * @brief Callback invoked once per registered metric by
 *        nrf_edgeai_obsv_for_each_metric().
 *
 * @param snap Read-only view over the metric's counters. Valid only for the
 *             duration of the callback.
 * @param user User pointer passed through from the iteration call.
 * @return true to continue iterating, false to stop early.
 */
typedef bool (*nrf_edgeai_obsv_metric_cb_t)(const nrf_edgeai_obsv_metric_snapshot_t *snap,
					    void *user);

/**
 * @brief Initializes observability context.
 *
 * Clears the full context and stores model metadata for future serialization.
 *
 * @param p_ctx Observability context to initialize.
 * @param p_model Model metadata to copy into context.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_init(nrf_edgeai_obsv_ctx_t *p_ctx, const nrf_edgeai_obsv_model_info_t *p_model);

/**
 * @brief Resets observability context runtime state.
 *
 * Clears inference counter and reinitializes each registered metric.
 * Model metadata and metric registrations are preserved.
 *
 * @param p_ctx Observability context to reset.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_reset(nrf_edgeai_obsv_ctx_t *p_ctx);

/**
 * @brief Registers a metric instance into the context.
 *
 * The metric init callback is invoked with @p p_cfg and the metric is appended
 * to the end of the internal metric list.
 *
 * @param p_ctx Observability context.
 * @param p_metric Metric descriptor to register.
 * @param p_cfg Pointer to metric-specific configuration (may be NULL).
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_register(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_t *p_metric,
			     const void *p_cfg);

/**
 * @brief Deregisters a metric instance from the context.
 *
 * If the metric is present in the context list, it is unlinked.
 * Deregistering a metric that is not in the list is a no-op.
 *
 * @param p_ctx Observability context.
 * @param p_metric Metric descriptor to remove.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_deregister(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_t *p_metric);

/**
 * @brief Updates all registered metrics with one inference output.
 *
 * @param p_ctx Observability context.
 * @param p_probs Pointer to class-probability array.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_update(nrf_edgeai_obsv_ctx_t *p_ctx, const float *p_probs);

/**
 * @brief Iterates over every registered metric and invokes @p cb with a
 *        finalized snapshot.
 *
 * Each metric's finalize() hook (if any) is called before its snapshot(), so
 * the callback always sees the metric's final view. Transport layers use this
 * to drive serialization without coupling the core library to a wire format.
 *
 * @param p_ctx Observability context.
 * @param cb Callback invoked once per metric. Returning false stops iteration.
 * @param user Opaque pointer forwarded to @p cb.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_for_each_metric(nrf_edgeai_obsv_ctx_t *p_ctx, nrf_edgeai_obsv_metric_cb_t cb,
				    void *user);

#ifdef __cplusplus
}
#endif

#endif /* NRF_EDGEAI_OBSV_H */
