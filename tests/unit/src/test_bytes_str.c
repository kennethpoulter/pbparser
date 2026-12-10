/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>
#include <string.h>
#include <zephyr/ztest.h>

struct bytes_msg {
	uint8_t raw[8];
	size_t raw_len;
	char str[8];
	size_t str_len;
	uint32_t after_skip;
};

static int bytes_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       void *user_data)
{
	struct bytes_msg *m = (struct bytes_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_bytes(ctx, m->raw, sizeof(m->raw));
	case 2:
		return pb_parser_set_string(ctx, m->str, sizeof(m->str));
	case 3:
		/* Returning 0 without setting dst skips the field */
		return 0;
	case 4:
		return pb_parser_set_varint(ctx, &m->after_skip, sizeof(m->after_skip));
	case 5:
		/* Test overriding skip with bytes in start_field */
		(void)pb_parser_skip(ctx);
		return pb_parser_set_bytes(ctx, m->raw, sizeof(m->raw));
	default:
		return pb_parser_skip(ctx);
	}
}

static void bytes_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                      size_t bytes_decoded, void *user_data)
{
	struct bytes_msg *m = (struct bytes_msg *)user_data;
	(void)ctx;
	(void)wire_type;

	if (tag == 1U) {
		m->raw_len = bytes_decoded;
	} else if (tag == 2U) {
		m->str_len = bytes_decoded;
	} else if (tag == 5U) {
		m->raw_len = bytes_decoded;
	}
}

ZTEST_SUITE(pb_parser_bytes_str, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_bytes_str, test_bytes_string_and_skip)
{
	/*
	 * field 1 (bytes):  4 bytes {DE AD BE EF}        -> 0A 04 DE AD BE EF
	 * field 2 (string): "hello" (5 bytes)            -> 12 05 68 65 6C 6C 6F
	 * field 3 (NULL skip bytes): 3 bytes {11 22 33}  -> 1A 03 11 22 33
	 * field 9 (unknown varint): 150                  -> 48 96 01
	 * field 10 (unknown fixed32): 4 bytes            -> 55 01 02 03 04
	 * field 11 (unknown fixed64): 8 bytes            -> 59 01 02 03 04 05 06 07 08
	 * field 4 (varint): after_skip = 99              -> 20 63
	 */
	const uint8_t wire[] = {
	        0x0A, 0x04, 0xDE, 0xAD, 0xBE, 0xEF, 0x12, 0x05, 'h',  'e',  'l',  'l',  'o',
	        0x1A, 0x03, 0x11, 0x22, 0x33, 0x48, 0x96, 0x01, 0x55, 0x01, 0x02, 0x03, 0x04,
	        0x59, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x20, 0x63,
	};

	struct bytes_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = bytes_start,
	        .end_field = bytes_end,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.raw_len, 4U, "raw_len mismatch");
	zassert_equal(msg.raw[0], 0xDEU, "raw[0] mismatch");
	zassert_equal(msg.raw[3], 0xEFU, "raw[3] mismatch");
	zassert_equal(msg.str_len, 5U, "str_len mismatch");
	zassert_str_equal(msg.str, "hello", "string mismatch");
	zassert_equal(msg.after_skip, 99U, "after_skip mismatch");
}

ZTEST(pb_parser_bytes_str, test_string_and_bytes_overflow)
{
	/* field 2 (string[8]): 8 chars leaves no room for NUL -> -ENOBUFS */
	const uint8_t str_overflow[] = {0x12, 0x08, '1', '2', '3', '4', '5', '6', '7', '8'};
	/* field 1 (bytes[8]): 9 bytes -> -ENOBUFS */
	const uint8_t bytes_overflow[] = {0x0A, 0x09, 1, 2, 3, 4, 5, 6, 7, 8, 9};

	struct bytes_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = bytes_start,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, str_overflow, sizeof(str_overflow)), -ENOBUFS,
	              "expected -ENOBUFS for string");

	zassert_equal(pb_parser_reset(&ctx), 0, "reset failed");
	zassert_equal(pb_parser_feed_buf(&ctx, bytes_overflow, sizeof(bytes_overflow)), -ENOBUFS,
	              "expected -ENOBUFS for bytes");
}

ZTEST(pb_parser_bytes_str, test_empty_bytes_string_and_override_skip)
{
	/*
	 * field 1 (empty bytes):  0A 00
	 * field 2 (empty string): 12 00 -> str[0] must become '\0'
	 * field 5 (skip overridden by bytes): 2A 02 AB CD
	 */
	const uint8_t wire[] = {
	        0x0A, 0x00, 0x12, 0x00, 0x2A, 0x02, 0xAB, 0xCD,
	};

	struct bytes_msg msg = {0};

	memset(msg.str, 'X', sizeof(msg.str));
	msg.raw_len = 99U;
	msg.str_len = 99U;

	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = bytes_start,
	        .end_field = bytes_end,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.str_len, 0U, "empty string len must be 0");
	zassert_str_equal(msg.str, "", "empty string must be NUL-terminated");
	zassert_equal(msg.raw_len, 2U, "overridden skip should decode 2 bytes");
	zassert_equal(msg.raw[0], 0xABU, "raw[0] mismatch");
	zassert_equal(msg.raw[1], 0xCDU, "raw[1] mismatch");
}
