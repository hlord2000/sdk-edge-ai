/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_MEMFAULT_H
#define NRF_EDGEAI_OBSV_MEMFAULT_H

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Binds the Memfault CDR transport to a observability context.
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
