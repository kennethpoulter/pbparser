# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
list(APPEND ZEPHYR_EXTRA_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(pbparser_unit_tests)

target_sources(app PRIVATE
  src/main.c
  src/test_varint.c
  src/test_fixed.c
  src/test_bytes_str.c
  src/test_submessage.c
  src/test_delimited.c
  src/test_zephyr_api.c
  src/test_edge_cases.c
  src/test_patterns.c
  src/test_corruption.c
)
