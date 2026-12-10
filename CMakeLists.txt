# SPDX-License-Identifier: Apache-2.0
# Standalone C17 build for non-Zephyr projects

cmake_minimum_required(VERSION 3.20.0)
project(pbparser VERSION 0.1.0 LANGUAGES C)

option(PB_PARSER_NO_64BIT "Disable 64-bit varint and fixed64 support" OFF)
option(PB_PARSER_RUNTIME_CHECKS "Enable runtime validation of caller API arguments" ON)
option(PB_PARSER_COVERAGE "Enable gcov code coverage instrumentation" OFF)

add_library(pbparser STATIC
  src/pb_parser.c
)

target_include_directories(pbparser PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(pbparser PUBLIC c_std_17)

if(PB_PARSER_NO_64BIT)
  target_compile_definitions(pbparser PUBLIC PB_PARSER_NO_64BIT=1)
endif()

if(NOT PB_PARSER_RUNTIME_CHECKS)
  target_compile_definitions(pbparser PUBLIC PB_PARSER_RUNTIME_CHECKS=0)
endif()

if(PB_PARSER_COVERAGE AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(pbparser PRIVATE --coverage -O0)
  target_link_options(pbparser INTERFACE --coverage)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(pbparser PRIVATE
    -Wall
    -Wextra
    -Werror
    -Wpedantic
    -Wshadow
    -Wconversion
  )
endif()
