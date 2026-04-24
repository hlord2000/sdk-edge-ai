/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_ENCODE_H
#define NRF_EDGEAI_OBSV_ENCODE_H

#include <stddef.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Encode observability context and metrics as CBOR.
 *
 * Wire format is defined in obsv.cddl.
 *
 * @param ctx Initialized context with registered metrics.
 * @param buf Output buffer.
 * @param max_len Size of @p buf.
 * @return Encoded byte count on success, 0 on encoding failure or overflow.
 *
 * @note Every registered metric is emitted. @c NRF_EDGEAI_OBSV_ENCODE_MAX_SIZE
 * in @c nrf_edgeai_obsv_encode_sizes.h is sized for the stock Kconfig metrics
 * only. Custom or larger snapshots need a larger @p buf and @p max_len.
 */
size_t nrf_edgeai_obsv_encode(nrf_edgeai_obsv_ctx_t *ctx, uint8_t *buf, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* NRF_EDGEAI_OBSV_ENCODE_H */
