/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>
#include <string.h>
#include <zephyr/ztest.h>

struct edge_msg {
	int8_t s8;
	int16_t s16;
	int32_t s32;
	uint16_t u16;
	uint32_t u32;
	uint8_t big_buf[140];
	size_t big_len;
	int custom_err;
};

static int edge_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                      void *user_data)
{
	struct edge_msg *m = (struct edge_msg *)user_data;
	(void)wire_type;

	if (m->custom_err < 0) {
		return m->custom_err;
	}

	switch (tag) {
	case 1:
		return pb_parser_set_svarint(ctx, &m->s8, sizeof(m->s8));
	case 2:
		return pb_parser_set_svarint(ctx, &m->s16, sizeof(m->s16));
	case 3:
		return pb_parser_set_svarint(ctx, &m->s32, sizeof(m->s32));
	case 4:
		return pb_parser_set_varint(ctx, &m->u16, sizeof(m->u16));
	case 5:
		return pb_parser_set_varint(ctx, &m->u32, sizeof(m->u32));
	case 6:
		return pb_parser_set_bytes(ctx, m->big_buf, sizeof(m->big_buf));
	case 10:
		/* No setter called -> auto-skip */
		return 0;
	case 11:
		return pb_parser_set_varint(ctx, NULL, 0U);
	case 12:
		return pb_parser_set_svarint(ctx, NULL, 0U);
	case 13:
		return pb_parser_set_fixed32(ctx, NULL, 0U);
	case 14:
		return pb_parser_set_fixed64(ctx, NULL, 0U);
	case 15:
		return pb_parser_set_string(ctx, NULL, 0U);
	case 16:
		return pb_parser_set_submessage(ctx, NULL);
	case 17:
		return pb_parser_set_bytes(ctx, NULL, 0U);
	case 20:
		/* Deliberate wire-type mismatches */
		return pb_parser_set_varint(ctx, &m->u32, sizeof(m->u32));
	case 21:
		return pb_parser_set_fixed32(ctx, &m->u32, sizeof(m->u32));
	case 22:
		return pb_parser_set_fixed64(ctx, &m->u32, 8U);
	case 23:
		return pb_parser_set_bytes(ctx, m->big_buf, sizeof(m->big_buf));
	case 24:
		return pb_parser_set_string(ctx, (char *)m->big_buf, sizeof(m->big_buf));
	case 25:
		return pb_parser_set_submessage(ctx, NULL);
	case 30:
		/* Invalid int size (3 bytes) */
		return pb_parser_set_varint(ctx, &m->u32, 3U);
	case 31:
		/* Undersized fixed64 (4 bytes) */
		return pb_parser_set_fixed64(ctx, &m->u32, 4U);
	case 32:
		/* Zero-capacity string */
		return pb_parser_set_string(ctx, (char *)m->big_buf, 0U);
	default:
		return pb_parser_skip(ctx);
	}
}

static void edge_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                     size_t bytes_decoded, void *user_data)
{
	struct edge_msg *m = (struct edge_msg *)user_data;
	(void)ctx;
	(void)wire_type;

	if (tag == 6U) {
		m->big_len = bytes_decoded;
	}
}

ZTEST_SUITE(pb_parser_edge_cases, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_edge_cases, test_int_widths_and_overflows)
{
	/*
	 * field 1 (s8):  -128 (zigzag 255 -> FF 01)
	 * field 2 (s16): -1000 (zigzag 1999 -> CF 0F)
	 * field 4 (u16): 65535 (FF FF 03)
	 */
	const uint8_t valid[] = {
	        0x08, 0xFF, 0x01, 0x10, 0xCF, 0x0F, 0x20, 0xFF, 0xFF, 0x03,
	};
	/* s8 overflow: +128 (zigzag 256 -> 80 02) */
	const uint8_t s8_ovf[] = {0x08, 0x80, 0x02};
	/* s16 overflow: +32768 (zigzag 65536 -> 80 80 04) */
	const uint8_t s16_ovf[] = {0x10, 0x80, 0x80, 0x04};
	/* u16 overflow: 65536 (80 80 04) */
	const uint8_t u16_ovf[] = {0x20, 0x80, 0x80, 0x04};

	struct edge_msg msg = {0};
	struct pb_parser_ctx ctx;
	static const struct pb_parser_config cfg = {
	        .start_field = edge_start,
	        .end_field = edge_end,
	};

	pb_parser_init(&ctx, &cfg, &msg);
	zassert_equal(pb_parser_feed_buf(&ctx, valid, sizeof(valid)), 0, "valid failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");
	zassert_equal(msg.s8, -128, "s8 mismatch");
	zassert_equal(msg.s16, -1000, "s16 mismatch");
	zassert_equal(msg.u16, 65535U, "u16 mismatch");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, s8_ovf, sizeof(s8_ovf)), -EOVERFLOW, "s8 ovf");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, s16_ovf, sizeof(s16_ovf)), -EOVERFLOW, "s16 ovf");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, u16_ovf, sizeof(u16_ovf)), -EOVERFLOW, "u16 ovf");

#ifndef PB_PARSER_NO_64BIT
	/* s32 overflow: 2^31 (zigzag 2^32 -> 80 80 80 80 10) */
	const uint8_t s32_ovf[] = {0x18, 0x80, 0x80, 0x80, 0x80, 0x10};
	/* u32 overflow: 2^32 (80 80 80 80 10) */
	const uint8_t u32_ovf[] = {0x28, 0x80, 0x80, 0x80, 0x80, 0x10};

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, s32_ovf, sizeof(s32_ovf)), -EOVERFLOW, "s32 ovf");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, u32_ovf, sizeof(u32_ovf)), -EOVERFLOW, "u32 ovf");
#endif
}

ZTEST(pb_parser_edge_cases, test_multibyte_len_autoskip_and_null_dst_enomem)
{
	/*
	 * field 6 (bytes, len = 130 -> 82 01): 130 bytes of 0x5A
	 * field 10 (auto-skip zero-len bytes): 52 00
	 */
	uint8_t wire[140];
	size_t idx = 0U;

	wire[idx++] = 0x32; /* tag 6, WT_STRING */
	wire[idx++] = 0x82; /* len = 130 (2-byte varint) */
	wire[idx++] = 0x01;
	memset(&wire[idx], 0x5A, 130U);
	idx += 130U;

	const uint8_t tail[] = {0x52, 0x00};

	memcpy(&wire[idx], tail, sizeof(tail));
	idx += sizeof(tail);

	struct edge_msg msg = {0};
	struct pb_parser_ctx ctx;
	static const struct pb_parser_config cfg = {
	        .start_field = edge_start,
	        .end_field = edge_end,
	};

	pb_parser_init(&ctx, &cfg, &msg);
	zassert_equal(pb_parser_feed_buf(&ctx, wire, idx), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");
	zassert_equal(msg.big_len, 130U, "big_len mismatch");
	zassert_equal(msg.big_buf[129], 0x5AU, "big_buf tail mismatch");

	/* NULL dst / sub_ctx in pb_parser_set_* must return -ENOMEM */
	const uint8_t null_dst_keys[][2] = {
	        {0x58, 0x01}, /* tag 11: set_varint(NULL) */
	        {0x60, 0x02}, /* tag 12: set_svarint(NULL) */
	        {0x6D, 0x01}, /* tag 13: set_fixed32(NULL) */
	        {0x71, 0x01}, /* tag 14: set_fixed64(NULL) */
	        {0x7A, 0x00}, /* tag 15: set_string(NULL) */
	        {0x82, 0x01}, /* tag 16: set_submessage(NULL) */
	        {0x8A, 0x01}, /* tag 17: set_bytes(NULL) */
	};

	for (size_t i = 0U; i < ARRAY_SIZE(null_dst_keys); i++) {
		pb_parser_reset(&ctx);
		zassert_equal(pb_parser_feed_buf(&ctx, null_dst_keys[i], 2U), -ENOMEM,
		              "NULL dst should return -ENOMEM for case %zu", i);
	}

	/* Test NULL start_field callback (auto-skips everything) */
	const uint8_t skip_all[] = {
	        0x52, 0x00, 0x58, 0x01, 0x6D, 0x01, 0x02, 0x03, 0x04, 0x71, 0x01,
	        0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x7A, 0x01, 0x41,
	};
	static const struct pb_parser_config null_cb_cfg = {
	        .start_field = NULL,
	};

	pb_parser_init(&ctx, &null_cb_cfg, NULL);
	zassert_equal(pb_parser_feed_buf(&ctx, skip_all, sizeof(skip_all)), 0,
	              "null start_field skip");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");
}

ZTEST(pb_parser_edge_cases, test_wire_mismatches_and_malformed_varints)
{
	struct edge_msg msg = {0};
	struct pb_parser_ctx ctx;
	static const struct pb_parser_config cfg = {
	        .start_field = edge_start,
	};

	/* Multi-byte tag decoding to 0 (0x80 0x00) -> -EBADMSG */
	const uint8_t zero_tag_multi[] = {0x80, 0x00};
	/* Overlong skipped varint (tag 10 auto-skip) -> -EOVERFLOW */
	const uint8_t skip_ovf[] = {
	        0x50, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01,
	};
	/* Overlong length varint -> -EOVERFLOW */
	const uint8_t len_ovf[] = {
	        0x32, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01,
	};

	pb_parser_init(&ctx, &cfg, &msg);
	zassert_equal(pb_parser_feed_buf(&ctx, zero_tag_multi, sizeof(zero_tag_multi)), -EBADMSG,
	              "multi-byte zero tag");
	zassert_equal(pb_parser_finish(&ctx), -EBADMSG, "finish returns sticky err");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, skip_ovf, sizeof(skip_ovf)), -EOVERFLOW,
	              "skip varint ovf");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, len_ovf, sizeof(len_ovf)), -EOVERFLOW,
	              "len varint ovf");

	/* Custom error returned from start_field */
	pb_parser_reset(&ctx);
	msg.custom_err = -ENOMEM;
	zassert_equal(pb_parser_feed(&ctx, 0x08), -ENOMEM, "custom start_field err");
	msg.custom_err = 0;

	/* Wire-type mismatches on setters (tags 20..25 with wrong wire types) */
	const uint8_t mismatch_keys[][2] = {
	        {0xA2, 0x01}, /* tag 20 (set_varint) sent as WT_STRING */
	        {0xA8, 0x01}, /* tag 21 (set_fixed32) sent as WT_VARINT */
	        {0xB0, 0x01}, /* tag 22 (set_fixed64) sent as WT_VARINT */
	        {0xB8, 0x01}, /* tag 23 (set_bytes) sent as WT_VARINT */
	        {0xC0, 0x01}, /* tag 24 (set_string) sent as WT_VARINT */
	        {0xC8, 0x01}, /* tag 25 (set_submessage) sent as WT_VARINT */
	};

	for (size_t i = 0U; i < ARRAY_SIZE(mismatch_keys); i++) {
		pb_parser_reset(&ctx);
		zassert_equal(pb_parser_feed_buf(&ctx, mismatch_keys[i], 2U), -EINVAL,
		              "wire mismatch %zu", i);
	}

#if PB_PARSER_RUNTIME_CHECKS
	/* Invalid destination sizes (tags 30..32) */
	const uint8_t bad_size_keys[][2] = {
	        {0xF0, 0x01}, /* tag 30 (set_varint size=3) */
	        {0xF9, 0x01}, /* tag 31 (set_fixed64 size=4) */
	        {0x82, 0x02}, /* tag 32 (set_string size=0) */
	};

	for (size_t i = 0U; i < ARRAY_SIZE(bad_size_keys); i++) {
		pb_parser_reset(&ctx);
		int ret = pb_parser_feed_buf(&ctx, bad_size_keys[i], 2U);

#ifdef PB_PARSER_NO_64BIT
		if (i == 1U) {
			zassert_equal(ret, -ENOTSUP, "fixed64 in 32-bit mode");
			continue;
		}
#endif
		zassert_equal(ret, -EINVAL, "bad size %zu", i);
	}
#endif
}

ZTEST(pb_parser_edge_cases, test_delimited_edge_cases)
{
	struct edge_msg msg = {0};
	struct pb_parser_delimited_ctx dctx;
	static const struct pb_parser_config cfg = {
	        .start_field = edge_start,
	        .end_field = edge_end,
	};

	/* Multi-byte frame length (133 bytes = 0x85 0x01): tag 6 + 2-byte len + 130 bytes */
	uint8_t big_frame[135];

	big_frame[0] = 0x85;
	big_frame[1] = 0x01;
	big_frame[2] = 0x32;
	big_frame[3] = 0x82;
	big_frame[4] = 0x01;
	memset(&big_frame[5], 0x33, 130U);

	zassert_equal(pb_parser_delimited_init(&dctx, &cfg, &msg), 0, "init");
	zassert_equal(pb_parser_delimited_feed_buf(&dctx, big_frame, sizeof(big_frame)),
	              PB_PARSER_FRAME_DONE, "multi-byte delimited frame");
	zassert_equal(msg.big_len, 130U, "big_len mismatch");

	/* Partial frame length varint -> finish returns -EBADMSG */
	zassert_equal(pb_parser_delimited_feed(&dctx, 0x80), 0, "partial len byte");
	zassert_equal(pb_parser_delimited_finish(&dctx), -EBADMSG, "partial len finish");
	/* Sticky error on subsequent feed and finish */
	zassert_equal(pb_parser_delimited_feed(&dctx, 0x00), -EBADMSG, "sticky feed");
	zassert_equal(pb_parser_delimited_finish(&dctx), -EBADMSG, "sticky finish");

	/* Overlong frame length varint -> -EOVERFLOW */
	const uint8_t overlong_frame_len[] = {
	        0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01,
	};

	pb_parser_delimited_reset(&dctx);
	zassert_equal(
	        pb_parser_delimited_feed_buf(&dctx, overlong_frame_len, sizeof(overlong_frame_len)),
	        -EOVERFLOW, "overlong frame len");

	/* Error inside frame payload propagates and latches */
	const uint8_t bad_payload[] = {0x02, 0x0B, 0x00}; /* invalid WT=3 inside frame */

	pb_parser_delimited_reset(&dctx);
	zassert_equal(pb_parser_delimited_feed_buf(&dctx, bad_payload, sizeof(bad_payload)),
	              -EBADMSG, "bad payload in frame");
}

#if PB_PARSER_RUNTIME_CHECKS
ZTEST(pb_parser_edge_cases, test_public_api_null_checks)
{
	struct pb_parser_ctx ctx = {0};
	struct pb_parser_delimited_ctx dctx = {0};
	uint8_t b = 0U;

	zassert_equal(pb_parser_init(NULL, NULL, NULL), -EINVAL, "init NULL");
	zassert_equal(pb_parser_reset(NULL), -EINVAL, "reset NULL");
	zassert_equal(pb_parser_feed(NULL, 0U), -EINVAL, "feed NULL");
	zassert_equal(pb_parser_feed(&ctx, 0U), -EINVAL, "feed uninit");
	zassert_equal(pb_parser_feed_buf(NULL, &b, 1U), -EINVAL, "feed_buf NULL");
	zassert_equal(pb_parser_finish(NULL), -EINVAL, "finish NULL");
	zassert_equal(pb_parser_last_error(NULL), -EINVAL, "last_error NULL");

	zassert_equal(pb_parser_delimited_init(NULL, NULL, NULL), -EINVAL, "d_init NULL");
	zassert_equal(pb_parser_delimited_reset(NULL), -EINVAL, "d_reset NULL");
	zassert_equal(pb_parser_delimited_feed(NULL, 0U), -EINVAL, "d_feed NULL");
	zassert_equal(pb_parser_delimited_feed(&dctx, 0U), -EINVAL, "d_feed uninit");
	zassert_equal(pb_parser_delimited_feed_buf(NULL, &b, 1U), -EINVAL, "d_feed_buf NULL");
	zassert_equal(pb_parser_delimited_finish(NULL), -EINVAL, "d_finish NULL");
	zassert_equal(pb_parser_delimited_last_error(NULL), -EINVAL, "d_last_error NULL");

	zassert_equal(pb_parser_skip(NULL), -EINVAL, "skip NULL");
	zassert_equal(pb_parser_set_varint(NULL, &b, 1U), -EINVAL, "set_varint NULL");
	zassert_equal(pb_parser_set_fixed32(NULL, &b, 4U), -EINVAL, "set_fixed32 NULL");
	zassert_equal(pb_parser_set_fixed64(NULL, &b, 8U), -EINVAL, "set_fixed64 NULL");
	zassert_equal(pb_parser_set_bytes(NULL, &b, 1U), -EINVAL, "set_bytes NULL");
	zassert_equal(pb_parser_set_string(NULL, (char *)&b, 1U), -EINVAL, "set_string NULL");
	zassert_equal(pb_parser_set_submessage(NULL, &ctx), -EINVAL, "set_submessage NULL");
}
#endif
