#
# Copyright (c) 2026 Nordic Semiconductor ASA
#
# SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
#

zephyr_library()

zephyr_library_sources(nrf_edgeai_obsv.c)

zephyr_library_sources_ifdef(CONFIG_NRF_EDGEAI_OBSV_METRIC_PROBS_DISTRIBUTION
  metrics/nrf_obsv_metric_probs_distribution.c
)

zephyr_library_sources_ifdef(CONFIG_NRF_EDGEAI_OBSV_METRIC_TRANSITION_MATRIX
  metrics/nrf_obsv_metric_transition_matrix.c
)

zephyr_compile_definitions(
  NRF_EDGEAI_OBSV_MAX_CLASSES=${CONFIG_NRF_EDGEAI_OBSV_MAX_CLASSES}
)

zephyr_compile_definitions_ifdef(CONFIG_NRF_EDGEAI_OBSV_METRIC_PROBS_DISTRIBUTION
  NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM=${CONFIG_NRF_EDGEAI_OBSV_PROBS_DISTRIBUTION_BIN_NUM}
)
