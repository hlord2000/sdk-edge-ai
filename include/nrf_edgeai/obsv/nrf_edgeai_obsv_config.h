/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_CONFIG_H
#define NRF_EDGEAI_OBSV_CONFIG_H

/* Compile-time caps that size the metric counter arrays. Wire-format version
 * numbers live in the transport layer (e.g. nrf_edgeai_obsv_memfault)
 * since the core library is wire-format agnostic.
 */

#ifndef NRF_EDGEAI_OBSV_MAX_CLASSES
#define NRF_EDGEAI_OBSV_MAX_CLASSES 4
#endif

#ifndef NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM
#define NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM 4
#endif

#endif /* NRF_EDGEAI_OBSV_CONFIG_H */
