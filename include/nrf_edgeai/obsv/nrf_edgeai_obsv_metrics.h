/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_METRICS_H
#define NRF_EDGEAI_OBSV_METRICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read-only view over one metric's accumulated counters.
 *
 * Produced by nrf_edgeai_obsv_metric_t::snapshot() and consumed by transport
 * layers (e.g. the Memfault CDR glue) to encode counters into whatever wire
 * format the transport chooses. @p counts points into a metric-owned shadow
 * buffer populated by snapshot(); the pointer stays valid until the next call
 * to snapshot() on the same metric (which overwrites the shadow).
 *
 * Counters are a row-major 2-D @c uint32_t matrix of @p num_rows x @p num_cols
 * elements. Metrics with 1-D data set @p num_cols to 1.
 *
 * Thread safety: the shadow decouples transport reads from the metric's live
 * counters, but snapshot() itself is not synchronized against concurrent
 * nrf_edgeai_obsv_update() calls. If the caller needs strict per-snapshot
 * invariants (e.g. row sums == num_inferences), ensure @c update() does not
 * overlap @c snapshot() (e.g. use the same mutex for both, or run both from
 * the same context). Without that, values in the shadow may straddle an update().
 */
typedef struct {
	/** @brief On-wire metric identifier. */
	uint32_t metric_id;
	/** @brief Metric payload version. */
	uint32_t version;
	/** @brief Number of rows in the counter matrix. */
	uint16_t num_rows;
	/** @brief Number of columns in the counter matrix. */
	uint16_t num_cols;
	/**
	 * @brief Row-major counter matrix, @p num_rows x @p num_cols uint32s.
	 *
	 * Pointer stays valid until the next call into the metric. Ownership
	 * remains with the metric; the transport must not free it.
	 */
	const uint32_t *counts;
} nrf_edgeai_obsv_metric_snapshot_t;

/**
 * @brief Observability metric operation table and list node.
 *
 * Each metric implementation provides a static instance of this structure
 * containing callbacks and a list link pointer. Metrics are registered into
 * the observability context as a singly linked list.
 */
typedef struct nrf_edgeai_obsv_metric_s {
	/**
	 * @brief Initializes metric internal state.
	 * @param p_cfg Pointer to implementation-specific configuration.
	 */
	void (*init)(const void *p_cfg);

	/**
	 * @brief Consumes one inference result.
	 * @param p_probs Pointer to class-probability array for one inference.
	 * @param n Number of entries in @p p_probs.
	 */
	void (*update)(const float *p_probs, uint8_t n);

	/**
	 * @brief Finalizes metric state before a snapshot is taken.
	 *
	 * May be NULL if the metric does not compute derived values.
	 */
	void (*finalize)(void);

	/**
	 * @brief Populates a read-only view over the metric's counters.
	 *
	 * Implementations set every field of @p out and copy live counters
	 * into a metric-owned shadow buffer that backs @p out->counts. The
	 * shadow pointer remains valid until the next call to snapshot() on
	 * the same metric. The copy is not atomic with respect to concurrent
	 * update() calls; callers requiring strict invariants must ensure
	 * update() does not overlap for_each_metric() (e.g. external mutex).
	 */
	void (*snapshot)(nrf_edgeai_obsv_metric_snapshot_t *out);

	/** @brief Pointer to next metric in context list. */
	struct nrf_edgeai_obsv_metric_s *p_next;
} nrf_edgeai_obsv_metric_t;

/**
 * @brief Runtime configuration for probability distribution metric.
 *
 * Pass to nrf_edgeai_obsv_register() as the p_cfg argument.
 * NULL p_cfg gives uniform bins over [0, 1].
 */
typedef struct {
	/**
	 * Array of (CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM + 1) edge values
	 * in ascending order over [0, 1], e.g. {0.0, 0.25, 0.5, 0.75, 1.0}
	 * for 4 uniform bins. NULL means uniform bins over [0, 1].
	 */
	const float *bin_edges;
} nrf_obsv_probs_dist_cfg_t;

/**
 * @brief Gets the built-in probability distribution metric descriptor.
 * @return Pointer to static metric operations; do not free.
 */
nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_probs_distribution_get(void);

/**
 * @brief Gets the built-in transition matrix metric descriptor.
 * @return Pointer to static metric operations; do not free.
 */
nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_transition_matrix_get(void);

/**
 * @brief Metric identifier values emitted by each metric's snapshot.
 */
enum nrf_edgeai_obsv_metric_id {
	NRF_EDGEAI_OBSV_METRIC_ID_TRANSITION_MATRIX = 2,
	NRF_EDGEAI_OBSV_METRIC_ID_PROBS_DISTRIBUTION = 3,
};

#ifdef __cplusplus
}
#endif

#endif /* NRF_EDGEAI_OBSV_METRICS_H */
