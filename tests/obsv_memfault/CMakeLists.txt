#
# Copyright (c) 2026 Nordic Semiconductor ASA
#
# SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
#

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(test_nrf_edgeai_obsv_memfault)

zephyr_include_directories(config)

# Generate a strict CBOR decoder from the module's CDDL schema so the test
# suite can verify that nrf_edgeai_obsv_memfault_collect() produces bytes that
# conform to obsv.cddl. Regenerated on every configure; CDDL drift fails the
# build, schema/encoder drift fails the conformance test case.
set(OBSV_CDDL ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/nrf_edgeai_obsv_memfault/obsv.cddl)
set(CDDL_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/cddl_gen)
set(CDDL_GEN_C ${CDDL_GEN_DIR}/cddl_decode.c)
set(CDDL_GEN_H ${CDDL_GEN_DIR}/cddl_decode.h)
set(CDDL_GEN_TYPES_H ${CDDL_GEN_DIR}/cddl_decode_types.h)

find_program(ZCBOR_EXECUTABLE zcbor REQUIRED)

add_custom_command(
  OUTPUT ${CDDL_GEN_C} ${CDDL_GEN_H} ${CDDL_GEN_TYPES_H}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CDDL_GEN_DIR}
  COMMAND ${ZCBOR_EXECUTABLE} code
          -c ${OBSV_CDDL}
          -d
          -t obsv-payload
          --output-c ${CDDL_GEN_C}
          --output-h ${CDDL_GEN_H}
          --output-h-types ${CDDL_GEN_TYPES_H}
          --default-max-qty 8
  DEPENDS ${OBSV_CDDL}
  COMMENT "Generating CBOR decoder from ${OBSV_CDDL}"
  VERBATIM
)

add_custom_target(cddl_gen DEPENDS ${CDDL_GEN_C} ${CDDL_GEN_H} ${CDDL_GEN_TYPES_H})
add_dependencies(app cddl_gen)

target_include_directories(app PRIVATE ${CDDL_GEN_DIR})

target_sources(app PRIVATE
  src/main.c
  src/decode.c
  ${CDDL_GEN_C}
)
