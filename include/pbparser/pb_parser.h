/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

/**
 * @file
 * @brief Lightweight, non-blocking, byte-by-byte Google Protocol Buffers parser.
 *
 * Pure C17 core with no RTOS or Zephyr dependencies. Suitable for feeding
 * bytes directly from a UART ISR or streaming buffer.
 */

#ifndef PBPARSER_PB_PARSER_H_
#define PBPARSER_PB_PARSER_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Positive return code indicating a length-delimited frame finished cleanly. */
#define PB_PARSER_FRAME_DONE 1

/**
 * @brief Enable runtime validation of caller-supplied public API arguments.
 *
 * Defaults to 1 (enabled). Set to 0 (or CONFIG_PB_PARSER_RUNTIME_CHECKS=n in
 * Zephyr) once application code is unit tested to reduce code size and ISR
 * latency. Wire-stream safety checks (buffer bounds, varint overflow, wire-type
 * mismatches) always remain enabled.
 */
#ifndef PB_PARSER_RUNTIME_CHECKS
#define PB_PARSER_RUNTIME_CHECKS 1
#endif

/** @brief Portable byte type (aligned with nanopb's pb_byte_t). */
typedef uint_least8_t pb_parser_byte_t;

#ifdef PB_PARSER_NO_64BIT
/** @brief Unsigned integer accumulator type (32-bit mode). */
typedef uint32_t pb_parser_uint_t;
/** @brief Signed integer accumulator type (32-bit mode). */
typedef int32_t pb_parser_int_t;
/** @brief Maximum number of bytes in a wire varint (32-bit mode). */
#define PB_PARSER_MAX_VARINT_BYTES 5U
#else
/** @brief Unsigned integer accumulator type (64-bit mode). */
typedef uint64_t pb_parser_uint_t;
/** @brief Signed integer accumulator type (64-bit mode). */
typedef int64_t pb_parser_int_t;
/** @brief Maximum number of bytes in a wire varint (64-bit mode). */
#define PB_PARSER_MAX_VARINT_BYTES 10U
#endif

/**
 * @brief Protobuf wire types (numeric values match nanopb's pb_wire_type_t).
 */
enum pb_parser_wire_type {
	/** Varint: int32, int64, uint32, uint64, sint32, sint64, bool, enum. */
	PB_PARSER_WT_VARINT = 0,
	/** 64-bit fixed: fixed64, sfixed64, double. */
	PB_PARSER_WT_64BIT = 1,
	/** Length-delimited: string, bytes, embedded messages, packed repeated. */
	PB_PARSER_WT_STRING = 2,
	/** 32-bit fixed: fixed32, sfixed32, float. */
	PB_PARSER_WT_32BIT = 5,
};

/*
 * Optional nanopb constant aliases.
 * Define PB_PARSER_NANOPB_COMPAT before including this header if you want
 * PB_WT_* aliases when nanopb's pb.h is not already included.
 */
#if defined(PB_PARSER_NANOPB_COMPAT) && !defined(PB_H_INCLUDED)
#define PB_WT_VARINT PB_PARSER_WT_VARINT
#define PB_WT_64BIT PB_PARSER_WT_64BIT
#define PB_WT_STRING PB_PARSER_WT_STRING
#define PB_WT_32BIT PB_PARSER_WT_32BIT
#endif

struct pb_parser_ctx;
struct pb_parser_delimited_ctx;

/**
 * @brief Internal state handler function pointer signature.
 *
 * @param ctx  Parser context.
 * @param byte Next input byte from the stream.
 * @return 0 on success, or a negative errno value on failure.
 */
typedef int (*pb_parser_state_fn_t)(struct pb_parser_ctx *ctx, uint8_t byte);

/**
 * @brief User callback invoked once a field tag and wire type have been decoded.
 *
 * Inside this callback, call one of the @c pb_parser_set_*() helpers (or
 * @c pb_parser_skip()) to configure where the field payload should be decoded.
 * If no helper is called, the field is automatically skipped.
 *
 * @param ctx       Parser context.
 * @param tag       Decoded Protobuf field number (1 .. 536870911).
 * @param wire_type Decoded Protobuf wire type.
 * @param user_data Opaque pointer passed via @c pb_parser_config.
 * @return 0 on success, or a negative errno value to abort parsing.
 */
typedef int (*pb_parser_start_field_cb_t)(struct pb_parser_ctx *ctx, uint32_t tag,
                                          enum pb_parser_wire_type wire_type, void *user_data);

/**
 * @brief Optional user callback invoked when a field finishes decoding.
 *
 * Useful for recording actual decoded byte counts for @c bytes / @c string
 * fields, setting @c has_<field> presence flags, or finalizing submessages.
 * Not invoked for skipped fields.
 *
 * @param ctx           Parser context.
 * @param tag           Field number that just completed.
 * @param wire_type     Wire type of the completed field.
 * @param bytes_decoded Number of payload bytes decoded (excluding string NUL).
 * @param user_data     Opaque pointer passed via @c pb_parser_config.
 */
typedef void (*pb_parser_end_field_cb_t)(struct pb_parser_ctx *ctx, uint32_t tag,
                                         enum pb_parser_wire_type wire_type, size_t bytes_decoded,
                                         void *user_data);

/**
 * @brief Configuration structure for initializing a @c pb_parser_ctx or
 *        @c pb_parser_delimited_ctx.
 */
struct pb_parser_config {
	/** Callback invoked after each field tag & wire type is decoded. */
	pb_parser_start_field_cb_t start_field;
	/** Optional callback invoked when each non-skipped field finishes decoding. */
	pb_parser_end_field_cb_t end_field;
};

/**
 * @brief Runtime state for an externally framed byte-by-byte Protobuf parser.
 *
 * All fields are managed internally; initialize with @c pb_parser_init().
 */
struct pb_parser_ctx {
	struct pb_parser_config cfg;
	void *user_data;
	pb_parser_state_fn_t state_fn;

	union {
		void *dst;
		struct pb_parser_ctx *sub_ctx;
	} target;

	union {
		size_t max_size;
		size_t len_remaining;
	} size;

	union {
		pb_parser_uint_t varint_acc;
		size_t bytes_decoded;
	} acc;

	union {
		uint32_t tag;
		int last_err;
	} meta;

	uint8_t wire_type;
	uint8_t shift;
	uint8_t field_flags;
	uint8_t byte_count;
};

/**
 * @brief Runtime state for a Protobuf length-delimited frame parser.
 *
 * Wraps @c struct pb_parser_ctx with leading-varint frame-size tracking so
 * delimited and externally framed APIs are strictly checked at compile time.
 * Initialize with @c pb_parser_delimited_init().
 */
struct pb_parser_delimited_ctx {
	struct pb_parser_ctx ctx;
	size_t frame_remaining;
};

/* --------------------------------------------------------------------------
 * Externally framed parser API (zero framing overhead hot path)
 * -------------------------------------------------------------------------- */

/**
 * @brief Initialize a parser context for externally framed Protobuf messages.
 *
 * @param ctx       Parser context to initialize.
 * @param cfg       Configuration containing callbacks (may live in ROM/flash).
 * @param user_data Opaque pointer stored in @p ctx and passed to callbacks.
 * @return 0 on success, -EINVAL if @p ctx or @p cfg is NULL.
 */
int pb_parser_init(struct pb_parser_ctx *ctx, const struct pb_parser_config *cfg, void *user_data);

/**
 * @brief Reset parser state and clear any sticky error.
 *
 * Preserves the configuration set at initialization.
 *
 * @param ctx Parser context to reset.
 * @return 0 on success, -EINVAL if @p ctx is NULL.
 */
int pb_parser_reset(struct pb_parser_ctx *ctx);

/**
 * @brief Feed a single byte into an externally framed parser context.
 *
 * Optimized hot path (single indirect state-function call, no framing overhead).
 * Safe to invoke from a UART ISR (non-blocking, O(1) per byte).
 * Once an error occurs, the parser latches into an error state and continues
 * returning the error code until @c pb_parser_reset() is called.
 *
 * @param ctx  Parser context initialized with @c pb_parser_init().
 * @param byte Next byte from the stream.
 * @return 0 on success, or a negative errno value on error.
 */
int pb_parser_feed(struct pb_parser_ctx *ctx, uint8_t byte);

/**
 * @brief Feed a buffer of bytes into an externally framed parser context.
 *
 * Stops immediately on the first error.
 *
 * @param ctx Parser context initialized with @c pb_parser_init().
 * @param buf Pointer to input bytes.
 * @param len Number of bytes to feed.
 * @return 0 if all bytes were consumed cleanly, or a negative errno value.
 */
int pb_parser_feed_buf(struct pb_parser_ctx *ctx, const uint8_t *buf, size_t len);

/**
 * @brief Verify that the parser is cleanly at a message/field boundary.
 *
 * Call this at the end of an externally framed message (e.g. COBS delimiter or
 * UART idle timeout) to ensure no field was truncated mid-stream.
 *
 * @param ctx Parser context.
 * @return 0 if at a clean boundary, or a negative errno value (-EBADMSG if
 *         truncated, or the sticky error code if already in error state).
 */
int pb_parser_finish(struct pb_parser_ctx *ctx);

/**
 * @brief Retrieve the last sticky error code (0 if no error).
 *
 * @param ctx Parser context.
 * @return 0 or negative errno value.
 */
int pb_parser_last_error(const struct pb_parser_ctx *ctx);

/* --------------------------------------------------------------------------
 * Length-delimited frame parser API (Protobuf leading-varint framing)
 * -------------------------------------------------------------------------- */

/**
 * @brief Initialize a parser context for Protobuf length-delimited frames.
 *
 * Each frame begins with an unsigned varint specifying the frame byte length
 * (standard Protobuf @c parseDelimitedFrom format). When the frame completes
 * cleanly, @c pb_parser_delimited_feed() returns @c PB_PARSER_FRAME_DONE (1)
 * and automatically prepares for the next frame.
 *
 * @param dctx      Delimited parser context to initialize.
 * @param cfg       Configuration containing callbacks (may live in ROM/flash).
 * @param user_data Opaque pointer stored in @p dctx->ctx and passed to callbacks.
 * @return 0 on success, -EINVAL if @p dctx or @p cfg is NULL.
 */
int pb_parser_delimited_init(struct pb_parser_delimited_ctx *dctx,
                             const struct pb_parser_config *cfg, void *user_data);

/**
 * @brief Reset delimited parser state and clear any sticky error.
 *
 * @param dctx Delimited parser context to reset.
 * @return 0 on success, -EINVAL if @p dctx is NULL.
 */
int pb_parser_delimited_reset(struct pb_parser_delimited_ctx *dctx);

/**
 * @brief Feed a single byte into a length-delimited parser context.
 *
 * @param dctx Delimited parser context initialized with @c pb_parser_delimited_init().
 * @param byte Next byte from the stream.
 * @return 0 on success, @c PB_PARSER_FRAME_DONE (1) when a delimited frame
 *         finishes, or a negative errno value on error.
 */
int pb_parser_delimited_feed(struct pb_parser_delimited_ctx *dctx, uint8_t byte);

/**
 * @brief Feed a buffer of bytes into a length-delimited parser context.
 *
 * Stops immediately on the first error or @c PB_PARSER_FRAME_DONE.
 *
 * @param dctx Delimited parser context initialized with @c pb_parser_delimited_init().
 * @param buf  Pointer to input bytes.
 * @param len  Number of bytes to feed.
 * @return 0 if all bytes were consumed cleanly, @c PB_PARSER_FRAME_DONE (1) if
 *         a delimited frame completed, or a negative errno value on error.
 */
int pb_parser_delimited_feed_buf(struct pb_parser_delimited_ctx *dctx, const uint8_t *buf,
                                 size_t len);

/**
 * @brief Verify that the delimited parser is cleanly between frames.
 *
 * @param dctx Delimited parser context.
 * @return 0 if cleanly between frames, or a negative errno value.
 */
int pb_parser_delimited_finish(struct pb_parser_delimited_ctx *dctx);

/**
 * @brief Retrieve the last sticky error code from a delimited parser context.
 *
 * @param dctx Delimited parser context.
 * @return 0 or negative errno value.
 */
int pb_parser_delimited_last_error(const struct pb_parser_delimited_ctx *dctx);

/* --------------------------------------------------------------------------
 * Destination setters (intended for use inside the start_field callback)
 * -------------------------------------------------------------------------- */

/**
 * @brief Configure the current PB_PARSER_WT_VARINT field to decode into @p dst.
 *
 * Supports integer destination sizes of 1, 2, 4, or 8 bytes (up to 4 bytes
 * when @c PB_PARSER_NO_64BIT is defined).
 *
 * @param ctx      Parser context.
 * @param dst      Destination integer pointer.
 * @param max_size Size in bytes of destination (sizeof(*dst)).
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type or
 *         size mismatch.
 */
int pb_parser_set_varint(struct pb_parser_ctx *ctx, void *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_VARINT field for ZigZag decoding.
 *
 * Decodes Protobuf @c sint32 / @c sint64 ZigZag-encoded signed varints into
 * 1, 2, 4, or 8-byte signed integers.
 *
 * @param ctx      Parser context.
 * @param dst      Destination signed integer pointer.
 * @param max_size Size in bytes of destination (sizeof(*dst)).
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type or
 *         size mismatch.
 */
int pb_parser_set_svarint(struct pb_parser_ctx *ctx, void *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_32BIT field to decode 4 bytes.
 *
 * Decodes little-endian @c fixed32, @c sfixed32, or @c float.
 *
 * @param ctx      Parser context.
 * @param dst      Destination pointer (>= 4 bytes).
 * @param max_size Size in bytes of destination (must be >= 4).
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type or
 *         size mismatch.
 */
int pb_parser_set_fixed32(struct pb_parser_ctx *ctx, void *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_64BIT field to decode 8 bytes.
 *
 * Decodes little-endian @c fixed64, @c sfixed64, or @c double.
 *
 * @param ctx      Parser context.
 * @param dst      Destination pointer (>= 8 bytes).
 * @param max_size Size in bytes of destination (must be >= 8).
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type or
 *         size mismatch.
 */
int pb_parser_set_fixed64(struct pb_parser_ctx *ctx, void *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_STRING field to decode raw bytes.
 *
 * Fails with -ENOBUFS if the decoded wire length exceeds @p max_size.
 *
 * @param ctx      Parser context.
 * @param dst      Destination byte buffer.
 * @param max_size Maximum capacity of @p dst in bytes.
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type mismatch.
 */
int pb_parser_set_bytes(struct pb_parser_ctx *ctx, void *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_STRING field to decode a C string.
 *
 * Reserves 1 byte for the trailing NUL terminator ('\\0'). Fails with -ENOBUFS
 * if the decoded wire length is >= @p max_size.
 *
 * @param ctx      Parser context.
 * @param dst      Destination char buffer.
 * @param max_size Total buffer capacity including NUL terminator.
 * @return 0 on success, -ENOMEM if @p dst is NULL, -EINVAL on wire-type mismatch
 *         or @p max_size == 0.
 */
int pb_parser_set_string(struct pb_parser_ctx *ctx, char *dst, size_t max_size);

/**
 * @brief Configure the current PB_PARSER_WT_STRING field as a nested submessage.
 *
 * Resets @p sub_ctx (which may be statically defined or heap-allocated by the
 * caller and must be initialized via @c pb_parser_init()) and feeds the
 * submessage's payload bytes into @p sub_ctx. When the submessage length
 * reaches zero, @c pb_parser_finish(sub_ctx) is verified.
 *
 * @param ctx     Parent parser context.
 * @param sub_ctx Initialized submessage parser context.
 * @return 0 on success, -ENOMEM if @p sub_ctx is NULL, -EINVAL on wire-type
 *         mismatch, uninitialized @p sub_ctx, or self-reference.
 */
int pb_parser_set_submessage(struct pb_parser_ctx *ctx, struct pb_parser_ctx *sub_ctx);

/**
 * @brief Skip the current field cleanly without storing its payload.
 *
 * Valid for any supported Protobuf wire type (varint, 32-bit, 64-bit, or
 * length-delimited).
 *
 * @param ctx Parser context.
 * @return 0 on success, -EINVAL if @p ctx is NULL or wire type invalid.
 */
int pb_parser_skip(struct pb_parser_ctx *ctx);

#ifdef __cplusplus
}
#endif

#endif /* PBPARSER_PB_PARSER_H_ */
