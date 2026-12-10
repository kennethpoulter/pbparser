/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#define PB_PARSER_NANOPB_COMPAT 1
#include <pbparser/pb_parser.h>
#include <zephyr/ztest.h>

struct varint_msg {
	uint8_t u8;
	uint32_t u32;
	int32_t i32_twos;
	int32_t s32;
#ifndef PB_PARSER_NO_64BIT
	uint64_t u64;
	int64_t s64;
#endif
	uint32_t big_tag_val;
	size_t end_count;
};

static int varint_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        void *user_data)
{
	struct varint_msg *m = (struct varint_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &m->u8, sizeof(m->u8));
	case 2:
		return pb_parser_set_varint(ctx, &m->u32, sizeof(m->u32));
	case 3:
		return pb_parser_set_varint(ctx, &m->i32_twos, sizeof(m->i32_twos));
	case 4:
		return pb_parser_set_svarint(ctx, &m->s32, sizeof(m->s32));
#ifndef PB_PARSER_NO_64BIT
	case 5:
		return pb_parser_set_varint(ctx, &m->u64, sizeof(m->u64));
	case 6:
		return pb_parser_set_svarint(ctx, &m->s64, sizeof(m->s64));
#endif
	case 300:
		return pb_parser_set_varint(ctx, &m->big_tag_val, sizeof(m->big_tag_val));
	case 536870911U:
		return pb_parser_set_varint(ctx, &m->big_tag_val, sizeof(m->big_tag_val));
	default:
		return pb_parser_skip(ctx);
	}
}

static void varint_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       size_t bytes_decoded, void *user_data)
{
	struct varint_msg *m = (struct varint_msg *)user_data;
	(void)ctx;
	(void)tag;
	(void)wire_type;
	(void)bytes_decoded;

	m->end_count++;
}

ZTEST_SUITE(pb_parser_varint, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_varint, test_nanopb_compat_constants)
{
	zassert_equal(PB_WT_VARINT, 0, "PB_WT_VARINT must be 0");
	zassert_equal(PB_WT_64BIT, 1, "PB_WT_64BIT must be 1");
	zassert_equal(PB_WT_STRING, 2, "PB_WT_STRING must be 2");
	zassert_equal(PB_WT_32BIT, 5, "PB_WT_32BIT must be 5");
}

ZTEST(pb_parser_varint, test_varint_and_svarint_decode)
{
	/*
	 * field 1 (varint): u8 = 200 (C8 01)
	 * field 2 (varint): u32 = 150000 (F0 93 09)
	 * field 4 (svarint): s32 = -250 -> zigzag 499 (F3 03)
	 * field 300 (multi-byte tag: (300<<3)|0 = 2400 -> E0 12): big_tag_val = 7 (07)
	 */
	const uint8_t wire[] = {
	        0x08, 0xC8, 0x01, 0x10, 0xF0, 0x93, 0x09, 0x20, 0xF3, 0x03, 0xE0, 0x12, 0x07,
	};

	struct varint_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = varint_start,
	        .end_field = varint_end,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.u8, 200U, "u8 mismatch");
	zassert_equal(msg.u32, 150000U, "u32 mismatch");
	zassert_equal(msg.s32, -250, "s32 zigzag mismatch");
	zassert_equal(msg.big_tag_val, 7U, "multi-byte tag value mismatch");
	zassert_equal(msg.end_count, 4U, "end_field count mismatch");
}

#ifndef PB_PARSER_NO_64BIT
ZTEST(pb_parser_varint, test_varint_64bit_and_negative_int32)
{
	/*
	 * field 3 (int32 -1 sign-extended 10-byte varint):
	 *   FF FF FF FF FF FF FF FF FF 01
	 * field 5 (uint64 max):
	 *   FF FF FF FF FF FF FF FF FF 01
	 * field 6 (sint64 -10000000000LL -> zigzag 19999999999 = 0x4A817C7FF):
	 *   FF 8F DF C0 4A
	 */
	const uint8_t wire[] = {
	        0x18, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x28, 0xFF, 0xFF,
	        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x30, 0xFF, 0x8F, 0xDF, 0xC0, 0x4A,
	};

	struct varint_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = varint_start,
	        .end_field = varint_end,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.i32_twos, -1, "negative int32 mismatch");
	zassert_equal(msg.u64, UINT64_MAX, "u64 max mismatch");
	zassert_equal(msg.s64, -10000000000LL, "s64 zigzag mismatch");
}
#endif

ZTEST(pb_parser_varint, test_varint_destination_overflow)
{
	/* field 1 is uint8_t, feed value 300 (AC 02) -> -EOVERFLOW */
	const uint8_t wire[] = {0x08, 0xAC, 0x02};
	struct varint_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = varint_start,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), -EOVERFLOW,
	              "expected -EOVERFLOW");
	/* Sticky error: subsequent feed still returns -EOVERFLOW */
	zassert_equal(pb_parser_feed(&ctx, 0x00), -EOVERFLOW, "expected sticky error");
}

ZTEST(pb_parser_varint, test_invalid_wire_type_and_zero_tag)
{
	struct varint_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = varint_start,
	};

	/* Wire type 3 (deprecated SGROUP) -> -EBADMSG */
	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed(&ctx, 0x0B), -EBADMSG, "expected -EBADMSG for WT=3");

	/* Tag 0, WT 0 -> -EBADMSG */
	zassert_equal(pb_parser_reset(&ctx), 0, "reset failed");
	zassert_equal(pb_parser_feed(&ctx, 0x00), -EBADMSG, "expected -EBADMSG for tag 0");
}

ZTEST(pb_parser_varint, test_max_tag_tag_overflow_and_truncated_finish)
{
	/*
	 * Max valid 29-bit tag = 536870911 (0x1FFFFFFF), WT = 0:
	 *   key = (0x1FFFFFFF << 3) | 0 = 0xFFFFFFF8
	 *   varint bytes: F8 FF FF FF 0F
	 *   value: 0x05
	 */
	const uint8_t max_tag_wire[] = {0xF8, 0xFF, 0xFF, 0xFF, 0x0F, 0x05};
	/* Tag overflow (> 29 bits): key 5th byte has value 0x10 */
	const uint8_t overflow_tag_wire[] = {0xF8, 0xFF, 0xFF, 0xFF, 0x10, 0x05};
	/* Overlong varint (> PB_PARSER_MAX_VARINT_BYTES) */
	const uint8_t overlong_varint[] = {
	        0x10, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01,
	};
	/* Truncated varint (MSB set on last byte) */
	const uint8_t truncated_wire[] = {0x10, 0x80};

	struct varint_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = varint_start,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, max_tag_wire, sizeof(max_tag_wire)), 0,
	              "max 29-bit tag should succeed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");
	zassert_equal(msg.big_tag_val, 5U, "max tag value mismatch");

	zassert_equal(pb_parser_reset(&ctx), 0, "reset failed");
	zassert_equal(pb_parser_feed_buf(&ctx, overflow_tag_wire, sizeof(overflow_tag_wire)),
	              -EOVERFLOW, "expected -EOVERFLOW for >29-bit tag");

	zassert_equal(pb_parser_reset(&ctx), 0, "reset failed");
	zassert_equal(pb_parser_feed_buf(&ctx, overlong_varint, sizeof(overlong_varint)),
	              -EOVERFLOW, "expected -EOVERFLOW for overlong varint");

	zassert_equal(pb_parser_reset(&ctx), 0, "reset failed");
	zassert_equal(pb_parser_feed_buf(&ctx, truncated_wire, sizeof(truncated_wire)), 0,
	              "feeding partial varint should return 0");
	zassert_equal(pb_parser_finish(&ctx), -EBADMSG,
	              "finish on truncated stream must return -EBADMSG");
}
