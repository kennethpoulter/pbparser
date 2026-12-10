/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>
#include <zephyr/ztest.h>

struct fixed_msg {
	uint32_t f32;
#ifndef PB_PARSER_NO_64BIT
	uint64_t f64;
#endif
	uint16_t too_small;
};

static int fixed_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       void *user_data)
{
	struct fixed_msg *m = (struct fixed_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_fixed32(ctx, &m->f32, sizeof(m->f32));
#ifndef PB_PARSER_NO_64BIT
	case 2:
		return pb_parser_set_fixed64(ctx, &m->f64, sizeof(m->f64));
#endif
	case 3:
		return pb_parser_set_fixed32(ctx, &m->too_small, sizeof(m->too_small));
	default:
		return pb_parser_skip(ctx);
	}
}

ZTEST_SUITE(pb_parser_fixed, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_fixed, test_fixed32_and_fixed64)
{
	/*
	 * field 1 (fixed32, WT=5 -> key 0x0D): 0x12345678 LE -> 78 56 34 12
	 * field 2 (fixed64, WT=1 -> key 0x11): 0x0102030405060708 LE
	 */
	const uint8_t wire[] = {
	        0x0D, 0x78, 0x56, 0x34, 0x12, 0x11, 0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,
	};

	struct fixed_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = fixed_start,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.f32, 0x12345678U, "fixed32 mismatch");
#ifndef PB_PARSER_NO_64BIT
	zassert_equal(msg.f64, 0x0102030405060708ULL, "fixed64 mismatch");
#endif
}

#if PB_PARSER_RUNTIME_CHECKS
ZTEST(pb_parser_fixed, test_fixed32_dst_too_small)
{
	/* field 3 (fixed32, WT=5 -> key 0x1D) with 2-byte dst -> -EINVAL */
	const uint8_t wire[] = {0x1D, 0x01, 0x02, 0x03, 0x04};
	struct fixed_msg msg = {0};
	struct pb_parser_ctx ctx;
	const struct pb_parser_config cfg = {
	        .start_field = fixed_start,
	};

	zassert_equal(pb_parser_init(&ctx, &cfg, &msg), 0, "init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), -EINVAL,
	              "expected -EINVAL for undersized fixed32 dst");
}
#endif
