/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_MEMFAULT_H
#define NRF_EDGEAI_OBSV_MEMFAULT_H

#include <stdbool.h>
#include <stdint.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_encode_sizes.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Memfault CDR staging structure.
 *
 * Application code must use @ref nrf_edgeai_obsv_memfault_init and @ref
 * nrf_edgeai_obsv_memfault_collect. Any other access holds @c obsv_mflt_lock (see @c
 * nrf_edgeai_obsv_memfault.c). With @c CONFIG_ZTEST the staging global has external linkage for
 * test resets.
 *
 * @note The @c buf field uses @c NRF_EDGEAI_OBSV_ENCODE_MAX_SIZE (see
 * @c nrf_edgeai_obsv_encode_sizes.h). If you register custom metrics or
 * snapshots larger than that budget, this transport is not sufficient unless
 * you extend staging elsewhere.
 */
typedef struct nrf_edgeai_obsv_mflt_staging {
	nrf_edgeai_obsv_ctx_t *ctx;
	uint8_t buf[NRF_EDGEAI_OBSV_ENCODE_MAX_SIZE];
	uint16_t len;
	bool ready;
	uint32_t staged_duration_ms;
	uint32_t last_collect_ms;
} nrf_edgeai_obsv_mflt_staging_t;

/**
 * @brief Binds the Memfault CDR transport to an observability context.
 *
 * Registers a Memfault Custom Data Recording source that will serve the
 * CBOR-encoded observability payload whenever the packetizer drains data.
 * Must be called once before nrf_edgeai_obsv_memfault_collect().
 *
 * @param p_ctx Observability context to read metrics from.
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_memfault_init(nrf_edgeai_obsv_ctx_t *p_ctx);

/**
 * @brief Encodes observability metrics as CBOR and stages them for Memfault.
 *
 * The CBOR blob is stored internally and handed out by the registered CDR
 * source on the next transport drain cycle (BT MDS or HTTP periodic upload).
 *
 * @return 0 on success, negative errno on failure.
 */
int nrf_edgeai_obsv_memfault_collect(void);

#ifdef __cplusplus
}
#endif

#endif /* NRF_EDGEAI_OBSV_MEMFAULT_H */
