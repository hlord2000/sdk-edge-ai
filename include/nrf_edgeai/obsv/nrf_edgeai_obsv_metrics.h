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

#include <nrf_edgeai/obsv/nrf_edgeai_obsv_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Read-only view over one metric's accumulated counters.
 *
 * Produced by nrf_edgeai_obsv_metric_t::snapshot() and consumed by transport
 * layers (e.g. the Memfault CDR glue) to serialize counters into whatever wire
 * format the transport chooses. The view points directly into the metric's
 * static state; it must not be mutated by the caller and is invalidated by the
 * next nrf_edgeai_obsv_update() for the same metric.
 *
 * Counters are a row-major 2-D @c uint32_t matrix of @p num_rows x @p num_cols
 * elements. Metrics with 1-D data set @p num_cols to 1.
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
	 * Implementations set every field of @p out. The data pointed to by
	 * @p out->counts must remain valid until the next metric call.
	 */
	void (*snapshot)(nrf_edgeai_obsv_metric_snapshot_t *out);

	/** @brief Pointer to next metric in context list. */
	struct nrf_edgeai_obsv_metric_s *p_next;
} nrf_edgeai_obsv_metric_t;

/* ---------- Probability Distribution metric ---------- */

/**
 * @brief Runtime configuration for probability distribution metric.
 *
 * Pass to nrf_edgeai_obsv_register() as the p_cfg argument.
 * NULL p_cfg gives uniform bins over [0, 1].
 */
typedef struct {
	/**
	 * Array of (NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM + 1) edge values
	 * in ascending order over [0, 1], e.g. {0.0, 0.25, 0.5, 0.75, 1.0}
	 * for 4 uniform bins. NULL means uniform bins over [0, 1].
	 */
	const float *bin_edges;
} nrf_obsv_probs_dist_cfg_t;

/**
 * @brief Returns probability distribution metric operations.
 * @return Pointer to metric operations for probability distribution.
 */
nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_probs_distribution(void);

/* ---------- Transition Matrix metric ---------- */

/**
 * @brief Returns transition matrix metric operations.
 * @return Pointer to metric operations for transition matrix.
 */
nrf_edgeai_obsv_metric_t *nrf_edgeai_obsv_metric_transition_matrix(void);

/* ---------- Metric identifiers on the wire ---------- */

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
