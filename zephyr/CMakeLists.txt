# SPDX-License-Identifier: Apache-2.0

if(CONFIG_PB_PARSER)
  zephyr_library_named(pbparser)

  zephyr_include_directories(../include)

  zephyr_library_sources(
    ../src/pb_parser.c
    src/k_pb_parser.c
  )

  if(NOT CONFIG_PB_PARSER_64BIT)
    zephyr_compile_definitions(PB_PARSER_NO_64BIT=1)
  endif()

  if(NOT CONFIG_PB_PARSER_RUNTIME_CHECKS)
    zephyr_compile_definitions(PB_PARSER_RUNTIME_CHECKS=0)
  endif()
endif()
