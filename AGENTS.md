# AGENTS.md — Coding Agent Guide for `pbparser`

This file defines the architectural invariants, coding standards, and verification workflow for AI coding agents working in this repository.

## 1. Repository Layout

- `include/pbparser/pb_parser.h` & `src/pb_parser.c` — Pure C17 core library (`pb_parser_*`). **Must have zero Zephyr or RTOS header dependencies.**
- `include/pbparser/k_pb_parser.h` & `zephyr/src/k_pb_parser.c` — Zephyr RTOS ISR-safe spinlock wrapper (`k_pb_parser_*`).
- `zephyr/` — Zephyr Out-of-Tree (OOT) module manifest (`module.yml`), `CMakeLists.txt`, and `Kconfig`.
- `CMakeLists.txt` — Standalone C17 build for non-Zephyr projects.
- `samples/` — Runnable Zephyr sample applications demonstrating static/dynamic submessages, dynamic bytes/strings, repeated submessages, `oneof` unions, and UART ISR delimited framing.
- `tests/unit/` — Zephyr Ztest unit test suites (`testcase.yaml`, `prj.conf`, `coverage.conf`, `src/test_*.c`).
- `scripts/coverage.sh` — Runs Ztest on `native_sim` with `CONFIG_COVERAGE=y` and prints `gcov -b -c` reports.

## 2. Architectural Invariants (Do Not Break)

1. **Naming Prefixes:**
   - Pure C core symbols: `pb_parser_*` / `PB_PARSER_*`
   - Zephyr-specific symbols: `k_pb_parser_*` / `CONFIG_PB_PARSER_*`
2. **Function-Pointer State Machine:**
   - `struct pb_parser_ctx` transitions via `ctx->state_fn = next_fn` — **do not** replace this with an `enum` + `switch` dispatcher.
   - Keep `pb_parser_feed()` minimal (no delimited-frame logic, no redundant `last_err` check since `parse_error` handles sticky errors).
3. **Compile-Time Delimited Separation:**
   - Externally framed (`struct pb_parser_ctx`) and length-delimited (`struct pb_parser_delimited_ctx`) contexts are separate types so mode mismatches fail at compile time.
   - Both share `const struct pb_parser_config`. Keep `user_data` in `struct pb_parser_ctx` (passed at `*_init()`) so configs can remain `static const` in flash/ROM.
4. **`PB_PARSER_RUNTIME_CHECKS` vs. Wire-Stream Safety:**
   - Caller-argument checks (`NULL` context/config/buffer pointers, invalid `max_size`, self-referential/uninitialized `sub_ctx`) must be gated by `#if PB_PARSER_RUNTIME_CHECKS`.
   - Wire-stream safety checks (invalid wire types, wire-type mismatch in setters, tag/varint/integer overflow, `bytes`/`string` `max_size` bounds, truncated `finish()`) must **always** remain enabled.
   - Never introduce unused-function or unused-parameter warnings when `PB_PARSER_RUNTIME_CHECKS=0` or `PB_PARSER_NO_64BIT=1`.
5. **ISR Safety:**
   - No blocking calls, no heap allocations inside library code, and no per-byte `LOG_*()` calls inside `k_pb_parser_feed*()`.
6. **Nanopb Compatibility:**
   - Preserve exact numeric values of `PB_PARSER_WT_VARINT (0)`, `PB_PARSER_WT_64BIT (1)`, `PB_PARSER_WT_STRING (2)`, `PB_PARSER_WT_32BIT (5)`.
   - Keep `PB_WT_*` aliases gated behind `#if defined(PB_PARSER_NANOPB_COMPAT) && !defined(PB_H_INCLUDED)`.
7. **Callbacks, `NULL` Destinations, and Compact Layout:**
   - Callback naming: always use `start_field` / `end_field` (`on_start_field` / `on_end_field`), never `start_pdata` / `end_pdata`.
   - `NULL` destination handling: `pb_parser_set_*()` must always return `-ENOMEM` when `dst` or `sub_ctx` is `NULL` (even when `PB_PARSER_RUNTIME_CHECKS=0`) so unchecked allocation failures in user code are never silently skipped. Skipping occurs via `pb_parser_skip()` or by returning `0` from `start_field` without calling a setter.
   - Compact zero-padded contexts: preserve the unioned layout of `struct pb_parser_ctx` (`target`, `size`, `acc`, `meta` with `last_err` keyed off `state_fn == parse_error`), the `{ ctx, frame_remaining }` layout of `struct pb_parser_delimited_ctx`, and direct little-endian byte writes for `fixed32`/`fixed64` via `parse_bytes()`.

## 3. Coding Style (Zephyr C17)

- **Standard:** C17 (`-std=c17 -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion`).
- **License header:** Every source, header, CMake, Kconfig, script, and YAML file must start with `SPDX-License-Identifier: Apache-2.0`.
- **Formatting:** Tabs for indentation (8-col), max line length 100, **mandatory braces `{ }` on every `if`, `else`, `for`, and `while`**.
- **Doxygen:** Document all public types, macros, and functions in `include/pbparser/*.h` with `@brief`, `@param`, and `@return`.
- Always run `clang-format` using the repository `.clang-format` before finishing edits.

## 4. Verification Commands

Run these checks after modifying code:

```bash
# 1. Formatting check (must pass with zero violations)
find include src zephyr/src tests samples -type f \( -name '*.c' -o -name '*.h' \) \
  -exec clang-format --dry-run --Werror {} +

# 2. Standalone C17 builds (64-bit, 32-bit, and runtime-checks disabled)
cmake -B build-64 -S . && cmake --build build-64
cmake -B build-32 -S . -DPB_PARSER_NO_64BIT=ON && cmake --build build-32
cmake -B build-nocheck -S . -DPB_PARSER_RUNTIME_CHECKS=OFF && cmake --build build-nocheck
rm -rf build-64 build-32 build-nocheck

# 3. Zephyr Ztest + gcov coverage (requires ZEPHYR_BASE)
ZEPHYR_BASE=/path/to/zephyrproject/zephyr ./scripts/coverage.sh

# 4. Zephyr Ztest with 32-bit and no-runtime-checks configs
west build -p always -b native_sim -d build-ztest-32 tests/unit -t run -- -DCONFIG_PB_PARSER_64BIT=n
west build -p always -b native_sim -d build-ztest-nochk tests/unit -t run -- -DCONFIG_PB_PARSER_RUNTIME_CHECKS=n
```

Clean up temporary `build-*` and `coverage/` directories before committing. Do not commit build artifacts.
