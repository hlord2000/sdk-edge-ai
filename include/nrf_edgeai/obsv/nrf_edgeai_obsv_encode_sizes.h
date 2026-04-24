/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#ifndef NRF_EDGEAI_OBSV_ENCODE_SIZES_H
#define NRF_EDGEAI_OBSV_ENCODE_SIZES_H

/**
 * @file nrf_edgeai/obsv/nrf_edgeai_obsv_encode_sizes.h
 *
 * Upper bound (in bytes) on the encoded observability payload produced by
 * @c nrf_edgeai_obsv_encode(). The output is CBOR (a compact binary format
 * similar in role to JSON). These numbers are a safe budget for buffer sizing,
 * not an exact wire size. See @c nrf_edgeai_obsv_encode.c for what gets
 * written. Increase the fixed parts if new fields are added to that encoder.
 */

/* --- fixed byte budgets (worst case per encoder layout) --- */

/** One unsigned 32-bit counter in the encoded stream (type tag + value, ≤5 bytes). */
#define _NRF_EDGEAI_OBSV_ENCODE_UINT32_WORST 5

/**
 * Bytes for the fixed outer part of the payload: labels and small values such
 * as format version, inference count, model id/class count/version, and the
 * list that holds each metric, not the large tables of counts inside metrics.
 */
#define _NRF_EDGEAI_OBSV_ENCODE_OUTER_FIXED 96

/**
 * Bytes for one metric entry before its data table: field names @c id, @c v,
 * @c d and the structure around them (see metric encoding in
 * @c nrf_edgeai_obsv_encode.c).
 */
#define _NRF_EDGEAI_OBSV_ENCODE_METRIC_BLOCK_FIXED 32

/**
 * Bytes of overhead for one row of a metric’s data table (the row of numbers
 * under @c "d"), excluding the per-cell counters themselves.
 */
#define _NRF_EDGEAI_OBSV_ENCODE_TABLE_ROW_FIXED 8

/* --- optional metrics (0 when the corresponding Kconfig option is off) --- */

#if defined(CONFIG_NRF_EDGEAI_OBSV_METRIC_PROBS_DISTRIBUTION)

#define _NRF_EDGEAI_OBSV_ENCODE_PD_PER_CLASS                                                       \
	(_NRF_EDGEAI_OBSV_ENCODE_TABLE_ROW_FIXED +                                                 \
	 (CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM *                                      \
	  _NRF_EDGEAI_OBSV_ENCODE_UINT32_WORST))

#define _NRF_EDGEAI_OBSV_ENCODE_PD                                                                 \
	(_NRF_EDGEAI_OBSV_ENCODE_METRIC_BLOCK_FIXED +                                              \
	 (CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES * _NRF_EDGEAI_OBSV_ENCODE_PD_PER_CLASS))

#else
#define _NRF_EDGEAI_OBSV_ENCODE_PD 0
#endif

#if defined(CONFIG_NRF_EDGEAI_OBSV_METRIC_TRANSITION_MATRIX)

#define _NRF_EDGEAI_OBSV_ENCODE_TM_PER_ROW                                                         \
	(_NRF_EDGEAI_OBSV_ENCODE_TABLE_ROW_FIXED +                                                 \
	 (CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES * _NRF_EDGEAI_OBSV_ENCODE_UINT32_WORST))

#define _NRF_EDGEAI_OBSV_ENCODE_TM                                                                 \
	(_NRF_EDGEAI_OBSV_ENCODE_METRIC_BLOCK_FIXED +                                              \
	 (CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES * _NRF_EDGEAI_OBSV_ENCODE_TM_PER_ROW))

#else
#define _NRF_EDGEAI_OBSV_ENCODE_TM 0
#endif

/**
 * @brief Largest encoded observability CBOR payload (bytes) from this header’s formula.
 *
 * Covers the built-in metrics (probs distribution and transition matrix) at
 * their Kconfig dimensions, plus the fixed outer document. You may register
 * additional metrics with @ref nrf_edgeai_obsv_register; each is encoded with
 * the same CBOR shape per metric as in @c nrf_edgeai_obsv_encode.c. If
 * any snapshot is larger than those assumptions, or you add extra metrics,
 * this value can be too small: use a larger output buffer and @p max_len for
 * @ref nrf_edgeai_obsv_encode, and size Memfault staging (or any other
 * sink) accordingly. @ref nrf_edgeai_obsv_encode returns 0 when the
 * buffer is too small.
 */
#define NRF_EDGEAI_OBSV_ENCODE_MAX_SIZE                                                            \
	(_NRF_EDGEAI_OBSV_ENCODE_OUTER_FIXED + _NRF_EDGEAI_OBSV_ENCODE_PD +                        \
	 _NRF_EDGEAI_OBSV_ENCODE_TM)

#endif /* NRF_EDGEAI_OBSV_ENCODE_SIZES_H */
