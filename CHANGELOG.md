# Changelog

All notable changes to `pbparser` will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- Pure C17 byte-by-byte non-blocking Protobuf parser (`pb_parser_*`) using a function-pointer state machine.
- Support for `varint`, ZigZag `svarint`, `fixed32`, `fixed64`, `bytes`, null-terminated `string`, nested `submessage`, and unknown field skipping (`pb_parser_skip` / `NULL`).
- Optional length-delimited Protobuf frame mode (`pb_parser_init_delimited`).
- Nanopb-compatible wire-type constants with collision-safe `PB_PARSER_NANOPB_COMPAT` aliases.
- Zephyr RTOS OOT module (`zephyr/module.yml`, `Kconfig`, `CMakeLists.txt`) and ISR-safe `k_pb_parser_*` spinlock wrapper.
- Zephyr Ztest unit test suites and `uart_isr_basic` sample application.
