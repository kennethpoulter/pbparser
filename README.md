# pbparser

A lightweight, non-blocking, byte-by-byte Google Protocol Buffers (Protobuf) wire-format parser written in C17 for embedded systems and Zephyr RTOS.

## Philosophy

I originally created this library for the purpose of decoding protobuf encoded packet headers inside an ISR when on an addressable serial bus (hundreds of nodes) and discarding the packet if it wasn't intended for the device node. This meant that the buffer was never written to a queue, saving RAM.

I do follow Petteri Aimonen nanopb project as my preferred way to encode messages and decode messages, but I wanted to have a decoder that could be used in tandem with nanopb that is more applicable to my particular use case.

## Features

- **Byte-by-byte, non-blocking decoding:** Feed one byte at a time directly from a UART ISR, DMA ring buffer, or stream without buffering the entire message.
- **Function-pointer state machine:** State transitions in `struct pb_parser_ctx` dispatch through function pointers rather than large `enum`/`switch` statements.
- **Zero Zephyr dependency in core:** All core symbols use the `pb_parser_*` prefix and depend only on standard C17 headers (`<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<errno.h>`). Clone directly into any bare-metal, RTOS, or POSIX project.
- **First-class Zephyr RTOS module:** Ships with `zephyr/module.yml`, `Kconfig`, `CMakeLists.txt`, and an ISR-safe `k_pb_parser_*` wrapper backed by `struct k_spinlock` and Zephyr logging.
- **Direct-to-struct decoding via `start_field` / `end_field`:** Decode `varint`, ZigZag `svarint`, `fixed32`, `fixed64`, `bytes`, null-terminated `string`, and nested `submessage` fields directly into statically or dynamically allocated structs with strict `max_size` bounds checking.
- **Nanopb-friendly constants:** Wire-type constants (`PB_PARSER_WT_VARINT`, `PB_PARSER_WT_64BIT`, `PB_PARSER_WT_STRING`, `PB_PARSER_WT_32BIT`) match nanopb's numeric values, with optional `#define PB_PARSER_NANOPB_COMPAT` aliases guarded against `PB_H_INCLUDED` so both libraries can be used in tandem.
- **Optional Protobuf length-delimited framing:** Supports both externally framed streams (`struct pb_parser_ctx` — zero framing overhead on the hot path) and compile-time type-safe leading-varint delimited frames (`struct pb_parser_delimited_ctx` / `pb_parser_delimited_*`).
- **Sticky error recovery:** Any size overflow, wire error, or invalid tag latches the parser into an error state until the caller cleans up and invokes `pb_parser_reset()`.

## Quick Example

```c
#include <pbparser/pb_parser.h>
#include <stdint.h>
#include <string.h>

struct sensor_msg {
	uint32_t id;
	int32_t temp_c;
	char label[16];
	bool has_id;
	bool has_temp;
	bool has_label;
};

static int on_start_field(struct pb_parser_ctx *ctx, uint32_t tag,
			  enum pb_parser_wire_type wire_type, void *user_data)
{
	struct sensor_msg *msg = (struct sensor_msg *)user_data;

	switch (tag) {
	case 1:  return pb_parser_set_varint(ctx, &msg->id, sizeof(msg->id));
	case 2:  return pb_parser_set_svarint(ctx, &msg->temp_c, sizeof(msg->temp_c));
	case 3:  return pb_parser_set_string(ctx, msg->label, sizeof(msg->label));
	default: return pb_parser_skip(ctx);
	}
}

static void on_end_field(struct pb_parser_ctx *ctx, uint32_t tag,
			 enum pb_parser_wire_type wire_type,
			 size_t bytes_decoded, void *user_data)
{
	struct sensor_msg *msg = (struct sensor_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 1) {
		msg->has_id = true;
	} else if (tag == 2) {
		msg->has_temp = true;
	} else if (tag == 3) {
		msg->has_label = true;
	}
}
```

## Integrating `pbparser`

### 1. Zephyr RTOS Module (`west.yml`)

Add `pbparser` to your workspace manifest:

```yaml
manifest:
  projects:
    - name: pbparser
      url: https://github.com/kennethpoulter/pbparser.git
      revision: main
      path: modules/lib/pbparser
```

Or inject locally via `ZEPHYR_EXTRA_MODULES` in your application `CMakeLists.txt` before `find_package(Zephyr ...)`:

```cmake
list(APPEND ZEPHYR_EXTRA_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/path/to/pbparser")
```

Enable in `prj.conf`:

```ini
CONFIG_PB_PARSER=y
# Optional: disable 64-bit varint/fixed64 support on tiny targets
# CONFIG_PB_PARSER_64BIT=n
```

For ISR-safe usage in Zephyr, include `<pbparser/k_pb_parser.h>` and use `k_pb_parser_*` (or `k_pb_parser_delimited_*` for length-delimited streams).

### 2. Standalone (Non-Zephyr) C17 Project

Clone `pbparser` as a git submodule and either add it via CMake:

```cmake
add_subdirectory(external/pbparser)
target_link_libraries(my_app PRIVATE pbparser)
```

Or compile `src/pb_parser.c` directly with `include/` in your include path (`-std=c17`).

## Samples

The `samples/` directory contains runnable Zephyr applications demonstrating common embedded patterns:

- `samples/simple_proto3` — Minimal proto3 decoding (`k_pb_parser_feed`, no `end_field` or `has_*` flags)
- `samples/uart_isr_basic` — Length-delimited UART stream decoding with `k_pb_parser_delimited_*`
- `samples/submessage_static` — Static stack-allocated nested submessage (zero heap)
- `samples/submessage_dynamic` — Heap-allocated submessage with normal decode and error cleanup (`free`)
- `samples/bytes_string_dynamic` — Heap-allocated string/bytes fields with normal decode and `-ENOBUFS` cleanup
- `samples/repeated_submessage_static` — Repeated submessages into a fixed stack array
- `samples/repeated_submessage_dynamic` — Repeated submessages with dynamic `realloc()` growth
- `samples/oneof_union_submessages` — Protobuf `oneof` using a C `union` of submessages and `which_submessage`

## Building & Running Unit Tests & Code Coverage

Unit tests use **Zephyr Ztest** and require a Zephyr workspace:

```bash
# Run with west build on native_sim
west build -b native_sim tests/unit -- -DZEPHYR_EXTRA_MODULES=$PWD
west build -t run

# Run with gcov line & branch coverage report
ZEPHYR_BASE=/path/to/zephyrproject/zephyr ./scripts/coverage.sh

# Or run via Twister
west twister -T tests/unit -p native_sim -x ZEPHYR_EXTRA_MODULES=$PWD
```

Standalone C17 library build check:

```bash
cmake -B build-standalone -S .
cmake --build build-standalone
```

## License

Licensed under the [Apache License, Version 2.0](LICENSE).
