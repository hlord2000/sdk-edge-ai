/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef TEST_OBSV_MEMFAULT_DECODE_H
#define TEST_OBSV_MEMFAULT_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>

#define TEST_NUM_CLASSES CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES
#define TEST_NUM_BINS	 CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM

/**
 * @brief Decoded representation of the CBOR payload produced by the
 *        Memfault transport.
 *
 * Only the two known metrics are understood. An unknown metric_id aborts the
 * decode with a failure so the tests stay tight about what they assert.
 */
struct test_decoded {
	uint32_t format_version;
	uint32_t num_inferences;
	struct {
		uint32_t id;
		uint32_t num_classes;
		uint32_t version;
	} model;
	uint32_t num_metrics;

	bool has_probs_distribution;
	struct {
		uint32_t id;
		uint32_t v;
		uint32_t dist[TEST_NUM_CLASSES][TEST_NUM_BINS];
	} probs_distribution;

	bool has_transition_matrix;
	struct {
		uint32_t id;
		uint32_t v;
		uint32_t matrix[TEST_NUM_CLASSES][TEST_NUM_CLASSES];
	} transition_matrix;
};

/**
 * @brief Parses a CBOR-encoded observability payload into @p out.
 *
 * @param buf Pointer to the CBOR buffer as handed over to Memfault.
 * @param len Buffer length in bytes.
 * @param out Output struct. Fully cleared on entry.
 * @return true if the payload parsed successfully, false on any decode error.
 */
bool test_decode_payload(const uint8_t *buf, size_t len, struct test_decoded *out);

#endif /* TEST_OBSV_MEMFAULT_DECODE_H */
