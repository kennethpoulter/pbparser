/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>
#include <zephyr/ztest.h>

struct delim_msg {
	uint32_t value;
};

static int delim_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       void *user_data)
{
	struct delim_msg *m = (struct delim_msg *)user_data;
	(void)wire_type;

	if (tag == 1U) {
		return pb_parser_set_varint(ctx, &m->value, sizeof(m->value));
	}
	return pb_parser_skip(ctx);
}

ZTEST_SUITE(pb_parser_delimited, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_delimited, test_back_to_back_and_empty_frames)
{
	/*
	 * Frame 1 (len=2): field 1 = 10 (08 0A)
	 * Frame 2 (len=0): empty frame  (00)
	 * Frame 3 (len=3): field 1 = 300 (08 AC 02)
	 */
	const uint8_t frame1[] = {0x02, 0x08, 0x0A};
	const uint8_t frame2[] = {0x00};
	const uint8_t frame3[] = {0x03, 0x08, 0xAC, 0x02};

	struct delim_msg msg = {0};
	struct pb_parser_delimited_ctx dctx;
	static const struct pb_parser_config cfg = {
	        .start_field = delim_start,
	};

	zassert_equal(pb_parser_delimited_init(&dctx, &cfg, &msg), 0, "delimited_init failed");

	zassert_equal(pb_parser_delimited_feed_buf(&dctx, frame1, sizeof(frame1)),
	              PB_PARSER_FRAME_DONE, "frame 1 should complete");
	zassert_equal(msg.value, 10U, "frame 1 value mismatch");

	zassert_equal(pb_parser_delimited_feed_buf(&dctx, frame2, sizeof(frame2)),
	              PB_PARSER_FRAME_DONE, "empty frame 2 should complete");

	zassert_equal(pb_parser_delimited_feed_buf(&dctx, frame3, sizeof(frame3)),
	              PB_PARSER_FRAME_DONE, "frame 3 should complete");
	zassert_equal(msg.value, 300U, "frame 3 value mismatch");
	zassert_equal(pb_parser_delimited_finish(&dctx), 0,
	              "finish at clean frame boundary failed");
}

ZTEST(pb_parser_delimited, test_truncated_frame_and_recovery)
{
	/* Frame declares len=2, but contains truncated 2-byte varint (08 80) */
	const uint8_t bad_frame[] = {0x02, 0x08, 0x80};
	const uint8_t good_frame[] = {0x02, 0x08, 0x2A};

	struct delim_msg msg = {0};
	struct pb_parser_delimited_ctx dctx;
	static const struct pb_parser_config cfg = {
	        .start_field = delim_start,
	};

	pb_parser_delimited_init(&dctx, &cfg, &msg);
	zassert_equal(pb_parser_delimited_feed_buf(&dctx, bad_frame, sizeof(bad_frame)), -EBADMSG,
	              "expected -EBADMSG for truncated frame");
	zassert_equal(pb_parser_delimited_last_error(&dctx), -EBADMSG, "last_error mismatch");

	/* Reset and recover cleanly */
	zassert_equal(pb_parser_delimited_reset(&dctx), 0, "reset failed");
	zassert_equal(pb_parser_delimited_feed_buf(&dctx, good_frame, sizeof(good_frame)),
	              PB_PARSER_FRAME_DONE, "recovery frame should succeed");
	zassert_equal(msg.value, 42U, "recovered value mismatch");
}
