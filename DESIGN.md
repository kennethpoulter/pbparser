# pbparser Design Document

## 1. Goals & Non-Goals

### Goals
- **Byte-by-byte, non-blocking decoding:** Feed one byte at a time (`O(1)` per byte, no blocking, no internal buffer allocation) so decoding can run directly inside a UART ISR or DMA ring-buffer consumer.
- **Zero RTOS dependency in core:** The core library (`pb_parser_*`) depends only on standard C17 headers (`<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<errno.h>`, `<limits.h>`, `<string.h>`) and can be dropped into any bare-metal, RTOS, or host project.
- **First-class Zephyr RTOS integration:** Ship as a Zephyr Out-of-Tree (OOT) module (`zephyr/module.yml`, `Kconfig`, `CMakeLists.txt`) with an ISR-safe `k_pb_parser_*` wrapper backed by `struct k_spinlock`.
- **Function-pointer state machine:** Dispatch states via `ctx->state_fn(ctx, byte)` rather than an `enum` + `switch` loop, keeping `pb_parser_feed()` to a single indirect tail-call.
- **Compile-time framing separation:** Keep externally framed parsing (`struct pb_parser_ctx`) completely free of delimited-framing state and branches, with a distinct `struct pb_parser_delimited_ctx` for Protobuf leading-varint framing.
- **ROM-resident configs:** Store callbacks in `const struct pb_parser_config` (usable as `static const` in flash) and per-instance `void *user_data` in `struct pb_parser_ctx`.
- **Nanopb coexistence:** Match nanopb's wire-type numeric values (`0, 1, 2, 5`) with collision-safe `PB_PARSER_WT_*` constants and opt-in `PB_PARSER_NANOPB_COMPAT` aliases guarded by `!defined(PB_H_INCLUDED)`.

### Non-Goals
- **Encoding / serialization:** `pbparser` is a decoder only. Pair with nanopb or a lightweight encoder when encoding is needed.
- **Code generation (`.proto` compiler):** Callers map field tags explicitly in `start_field`, giving full control over static vs. dynamic allocation, bounds, and memory layout.
- **Deprecated Protobuf groups (`SGROUP`/`EGROUP`, wire types 3 & 4):** Rejected with `-EBADMSG`.

---

## 2. Module & Symbol Architecture

```text
Pure C17 Core (no Zephyr headers)          Zephyr OOT Layer
---------------------------------          ----------------
include/pbparser/pb_parser.h               include/pbparser/k_pb_parser.h
src/pb_parser.c                            zephyr/src/k_pb_parser.c
CMakeLists.txt (standalone)                zephyr/{module.yml,CMakeLists.txt,Kconfig}
Prefix: pb_parser_* / PB_PARSER_*          Prefix: k_pb_parser_* / CONFIG_PB_PARSER_*
```

- **Pure C17 core (`pb_parser_*`):** Contains all wire-format decoding, state functions, destination setters, and `pb_parser_delimited_*` framing.
- **Zephyr wrapper (`k_pb_parser_*`):** Embeds `struct pb_parser_ctx` (or `struct pb_parser_delimited_ctx`) alongside `struct k_spinlock`, protecting concurrent ISR feeding and thread resets/inspection without invoking blocking primitives or per-byte ISR logging.

---

## 3. Function-Pointer State Machine

Every parser state is a `static` function matching:

```c
typedef int (*pb_parser_state_fn_t)(struct pb_parser_ctx *ctx, uint8_t byte);
```

When `PB_PARSER_RUNTIME_CHECKS=0`, `pb_parser_feed(ctx, byte)` reduces to `return ctx->state_fn(ctx, byte);`.

```mermaid
stateDiagram-v2
    [*] --> parse_wt_tag : pb_parser_init / reset
    parse_wt_tag --> parse_tag : MSB set (multi-byte tag)
    parse_wt_tag --> dispatch_start_field : MSB clear (1-byte tag)
    parse_tag --> dispatch_start_field : MSB clear
    dispatch_start_field --> parse_varint : set_varint / set_svarint
    dispatch_start_field --> parse_fixed : set_fixed32 / set_fixed64
    dispatch_start_field --> parse_len : WT_STRING (bytes/string/submsg/skip)
    dispatch_start_field --> parse_skip_varint : skip + WT_VARINT
    dispatch_start_field --> parse_skip_fixed : skip + WT_32/64BIT
    parse_len --> parse_bytes : set_bytes / set_string (len > 0)
    parse_len --> parse_submessage : set_submessage (len > 0)
    parse_len --> parse_skip_bytes : skip (len > 0)
    parse_len --> parse_wt_tag : len == 0 (immediate completion)
    parse_varint --> parse_wt_tag : done -> end_field
    parse_fixed --> parse_wt_tag : done -> end_field
    parse_bytes --> parse_wt_tag : done -> end_field
    parse_submessage --> parse_wt_tag : len==0 -> finish(sub) -> end_field
    parse_skip_varint --> parse_wt_tag : done
    parse_skip_fixed --> parse_wt_tag : done
    parse_skip_bytes --> parse_wt_tag : done
    parse_wt_tag --> parse_error : invalid WT / tag==0
    parse_tag --> parse_error : >29-bit tag / tag==0
    parse_varint --> parse_error : varint / dst overflow
    parse_len --> parse_error : len > max_size (-ENOBUFS)
    parse_submessage --> parse_error : child error / truncated
    parse_error --> parse_wt_tag : pb_parser_reset
```

### Sticky Error Semantics
Any error calls `set_error(ctx, err)`, which stores `ctx->last_err = err` and sets `ctx->state_fn = parse_error`. All subsequent `pb_parser_feed()` calls execute `parse_error()` and return `ctx->last_err` until the caller cleans up its data structures and calls `pb_parser_reset()`.

---

## 4. Callback Contract & Memory Layout

1. **`start_field(ctx, tag, wire_type, user_data)`:**
   - Invoked once a field's tag and wire type have been decoded.
   - The user switches on `tag` and calls one of the destination setters (`pb_parser_set_varint`, `pb_parser_set_svarint`, `pb_parser_set_fixed32`, `pb_parser_set_fixed64`, `pb_parser_set_bytes`, `pb_parser_set_string`, `pb_parser_set_submessage`, or `pb_parser_skip`).
   - Passing `dst == NULL` (or `sub_ctx == NULL`) to any `pb_parser_set_*()` returns `-ENOMEM` (protecting against unchecked allocation failures in user code). To skip a field, either call `pb_parser_skip(ctx)` or return `0` without calling a setter.
   - Returning a negative `errno` (e.g., `-ENOMEM`, `-ENOBUFS`, `-EINVAL`) immediately latches the parser into `parse_error`.
2. **`end_field(ctx, tag, wire_type, bytes_decoded, user_data)` (optional):**
   - Invoked when a non-skipped field finishes decoding.
   - Used to record actual `bytes` length, set `has_<field>` presence flags, increment repeated-item counts, or update a `oneof` discriminator (`which_submessage`).
3. **Per-field flags:**
   - Packed into a single `uint8_t field_flags` bitmask (`CONFIGURED`, `SVARINT`, `STRING`, `SUBMESSAGE`, `SKIP`), cleared in one instruction on every new field and overwritten atomically by each setter.

---

## 5. Wire-Format Rules & Safety Boundaries

### Integer & Fixed Decoding
- **Varints (`PB_PARSER_WT_VARINT`):** Supports 1-, 2-, 4-, and 8-byte destinations (up to 4 bytes when `PB_PARSER_NO_64BIT` is defined). Accepts both unsigned values and 10-byte sign-extended negative two's-complement `int32`/enum encodings.
- **ZigZag (`pb_parser_set_svarint`):** Decoded using pure unsigned arithmetic `(raw >> 1U) ^ ((pb_parser_uint_t)0U - (raw & 1U))` + `memcpy`, then range-checked against `INT{8,16,32}_MIN..MAX`.
- **Fixed32 / Fixed64:** Assembled in little-endian byte order and written via `memcpy` for strict alignment and host-endian portability.
- **Strings (`pb_parser_set_string`):** Always reserves 1 byte for `'\0'` (`len >= max_size` fails with `-ENOBUFS` immediately at `parse_len` before writing payload bytes).

### `PB_PARSER_RUNTIME_CHECKS` Boundary
- **Gated by `PB_PARSER_RUNTIME_CHECKS` (default `1`, Zephyr `CONFIG_PB_PARSER_RUNTIME_CHECKS=y`):** Caller programming-contract checks (`NULL` context/config/buffer pointers, invalid integer `max_size`, fixed32/64 `max_size` minimums, `max_size == 0` for strings, self-referential or uninitialized `sub_ctx`). Can be disabled once application callbacks are thoroughly unit tested to minimize ISR latency and flash footprint.
- **Always enabled (cannot be compiled out):** Untrusted wire-stream validation — wire-type validity, wire-type mismatch checks in setters, tag `0` and `>29`-bit tag overflow, varint overflow (`>10` or `>5` bytes), destination integer range overflow, `bytes`/`string` `max_size` bounds (`-ENOBUFS`), and truncated-stream detection in `pb_parser_finish()`.

---

## 6. Delimited Framing (`struct pb_parser_delimited_ctx`)

Protobuf wire format is not self-delimiting. Rather than adding branches to `pb_parser_feed()`, length-delimited Protobuf framing (`parseDelimitedFrom` — a leading unsigned varint frame length followed by frame payload bytes) is provided via a separate wrapper struct `struct pb_parser_delimited_ctx` and `pb_parser_delimited_*()` APIs:

- Reuses `struct pb_parser_config` directly.
- Returns `0` while consuming bytes, `PB_PARSER_FRAME_DONE` (`1`) when the final byte of a frame completes cleanly at a field boundary (including valid zero-length frames), or a negative `errno` on error.
- Automatically prepares for the next leading length varint after returning `PB_PARSER_FRAME_DONE`.

---

## 7. Submessages, Repeated Fields & `oneof` Patterns

- **Static submessage:** Embed child struct + child `struct pb_parser_ctx` in the parent struct (`samples/submessage_static`).
- **Dynamic submessage / bytes / string:** Allocate in `start_field` (after verifying `wire_type == PB_PARSER_WT_STRING`), free in a centralized cleanup function on any error or after message consumption (`samples/submessage_dynamic`, `samples/bytes_string_dynamic`).
- **Repeated submessages:** Reuse a single `struct pb_parser_ctx` in the parent struct, re-initializing its `user_data` to point to the next array slot (static array with `-ENOBUFS` cap or bounded `realloc()` growth), and increment `count` in `end_field` (`samples/repeated_submessage_static`, `samples/repeated_submessage_dynamic`).
- **`oneof` union of submessages:** Store submessage structs in a C `union` with a `which_submessage` enum. When `start_field` sees a different branch, clear the union (and free any prior dynamic branch if applicable) before decoding; set `which_submessage` in `end_field` (`samples/oneof_union_submessages`).

---

## 8. Verification & Coverage

- **Standalone C17:** Built with GCC/Clang `-std=c17 -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion` across 64-bit, 32-bit (`PB_PARSER_NO_64BIT=ON`), and `PB_PARSER_RUNTIME_CHECKS=OFF`.
- **Zephyr Ztest:** 8 suites (24 tests) under `tests/unit/` targeting `native_sim` and `qemu_cortex_m3` across 64-bit, 32-bit, and `CONFIG_PB_PARSER_RUNTIME_CHECKS=n`.
- **Code coverage:** `scripts/coverage.sh` builds and runs `tests/unit` with `CONFIG_COVERAGE=y` on `native_sim` and generates `gcov -b -c` line & branch reports (and optional `lcov`/`genhtml` HTML output).
