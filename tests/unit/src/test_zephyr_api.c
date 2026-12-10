/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/k_pb_parser.h>
#include <zephyr/ztest.h>

struct zephyr_msg {
	uint32_t counter;
};

static int zephyr_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        void *user_data)
{
	struct zephyr_msg *m = (struct zephyr_msg *)user_data;
	(void)wire_type;

	if (tag == 1U) {
		return pb_parser_set_varint(ctx, &m->counter, sizeof(m->counter));
	}
	return pb_parser_skip(ctx);
}

ZTEST_SUITE(k_pb_parser_zephyr, NULL, NULL, NULL, NULL, NULL);

ZTEST(k_pb_parser_zephyr, test_spinlock_wrapper_lifecycle)
{
	const uint8_t wire[] = {0x08, 0x7B}; /* field 1 = 123 */
	struct zephyr_msg msg = {0};
	struct k_pb_parser_ctx kctx;
	const struct pb_parser_config cfg = {
	        .start_field = zephyr_start,
	};

	zassert_equal(k_pb_parser_init(&kctx, &cfg, &msg), 0, "k_pb_parser_init failed");
	zassert_equal(k_pb_parser_feed(&kctx, wire[0]), 0, "feed byte 0 failed");
	zassert_equal(k_pb_parser_feed(&kctx, wire[1]), 0, "feed byte 1 failed");
	zassert_equal(k_pb_parser_finish(&kctx), 0, "k_pb_parser_finish failed");
	zassert_equal(k_pb_parser_last_error(&kctx), 0, "expected no error");
	zassert_equal(msg.counter, 123U, "counter mismatch");
	zassert_equal(k_pb_parser_reset(&kctx), 0, "k_pb_parser_reset failed");

	msg.counter = 0U;
	zassert_equal(k_pb_parser_feed_buf(&kctx, wire, sizeof(wire)), 0, "feed_buf failed");
	zassert_equal(msg.counter, 123U, "feed_buf counter mismatch");

	/* Delimited mode via k_pb_parser_delimited_* */
	const uint8_t delim[] = {0x02, 0x08, 0x2A};
	struct k_pb_parser_delimited_ctx kdctx;
	const struct pb_parser_config dcfg = {
	        .start_field = zephyr_start,
	};

	msg.counter = 0U;
	zassert_equal(k_pb_parser_delimited_init(&kdctx, &dcfg, &msg), 0,
	              "k_pb_parser_delimited_init failed");
	zassert_equal(k_pb_parser_delimited_feed_buf(&kdctx, delim, sizeof(delim)),
	              PB_PARSER_FRAME_DONE, "expected PB_PARSER_FRAME_DONE");
	zassert_equal(msg.counter, 42U, "delimited counter mismatch");

	/* Single-byte k_pb_parser_delimited_feed */
	msg.counter = 0U;
	zassert_equal(k_pb_parser_delimited_feed(&kdctx, delim[0]), 0, "d_feed 0");
	zassert_equal(k_pb_parser_delimited_feed(&kdctx, delim[1]), 0, "d_feed 1");
	zassert_equal(k_pb_parser_delimited_feed(&kdctx, delim[2]), PB_PARSER_FRAME_DONE,
	              "d_feed 2");
	zassert_equal(msg.counter, 42U, "single-byte delimited counter mismatch");

	zassert_equal(k_pb_parser_delimited_finish(&kdctx), 0, "delimited finish failed");
	zassert_equal(k_pb_parser_delimited_last_error(&kdctx), 0, "expected no error");
	zassert_equal(k_pb_parser_delimited_reset(&kdctx), 0, "delimited reset failed");

#if PB_PARSER_RUNTIME_CHECKS
	zassert_equal(k_pb_parser_init(NULL, &cfg, NULL), -EINVAL, "k_init NULL");
	zassert_equal(k_pb_parser_reset(NULL), -EINVAL, "k_reset NULL");
	zassert_equal(k_pb_parser_feed(NULL, 0U), -EINVAL, "k_feed NULL");
	zassert_equal(k_pb_parser_feed_buf(NULL, wire, sizeof(wire)), -EINVAL, "k_feed_buf NULL");
	zassert_equal(k_pb_parser_finish(NULL), -EINVAL, "k_finish NULL");
	zassert_equal(k_pb_parser_last_error(NULL), -EINVAL, "k_last_error NULL");

	zassert_equal(k_pb_parser_delimited_init(NULL, &dcfg, NULL), -EINVAL, "kd_init NULL");
	zassert_equal(k_pb_parser_delimited_reset(NULL), -EINVAL, "kd_reset NULL");
	zassert_equal(k_pb_parser_delimited_feed(NULL, 0U), -EINVAL, "kd_feed NULL");
	zassert_equal(k_pb_parser_delimited_feed_buf(NULL, delim, sizeof(delim)), -EINVAL,
	              "kd_feed_buf NULL");
	zassert_equal(k_pb_parser_delimited_finish(NULL), -EINVAL, "kd_finish NULL");
	zassert_equal(k_pb_parser_delimited_last_error(NULL), -EINVAL, "kd_last_error NULL");
#endif
}
