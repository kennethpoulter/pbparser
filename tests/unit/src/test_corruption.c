/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Memory-corruption (canary guard) and stream-corruption (truncation,
 * systematic bit-flip, and seeded pseudo-random fuzz) tests.
 */

#include <pbparser/pb_parser.h>
#include <string.h>
#include <zephyr/ztest.h>

#define CANARY_BYTE 0xAAU
#define CANARY_LEN 8U

struct guarded_sub {
	uint8_t g0[CANARY_LEN];
	uint32_t val;
	uint8_t g1[CANARY_LEN];
};

struct guarded_msg {
	uint8_t g0[CANARY_LEN];
	uint8_t u8;
	uint8_t g1[CANARY_LEN];
	int16_t s16;
	uint8_t g2[CANARY_LEN];
	uint32_t f32;
	uint8_t g3[CANARY_LEN];
#ifndef PB_PARSER_NO_64BIT
	uint64_t f64;
	uint8_t g4[CANARY_LEN];
#endif
	uint8_t raw[8];
	uint8_t g5[CANARY_LEN];
	char str[8];
	uint8_t g6[CANARY_LEN];
	struct guarded_sub sub;
	uint8_t g7[CANARY_LEN];
	struct pb_parser_ctx sub_ctx;
};

static void init_canaries(struct guarded_msg *m)
{
	memset(m, 0, sizeof(*m));
	memset(m->g0, CANARY_BYTE, CANARY_LEN);
	memset(m->g1, CANARY_BYTE, CANARY_LEN);
	memset(m->g2, CANARY_BYTE, CANARY_LEN);
	memset(m->g3, CANARY_BYTE, CANARY_LEN);
#ifndef PB_PARSER_NO_64BIT
	memset(m->g4, CANARY_BYTE, CANARY_LEN);
#endif
	memset(m->g5, CANARY_BYTE, CANARY_LEN);
	memset(m->g6, CANARY_BYTE, CANARY_LEN);
	memset(m->sub.g0, CANARY_BYTE, CANARY_LEN);
	memset(m->sub.g1, CANARY_BYTE, CANARY_LEN);
	memset(m->g7, CANARY_BYTE, CANARY_LEN);
}

static void assert_canary_buf(const uint8_t *buf, const char *name)
{
	for (size_t i = 0U; i < CANARY_LEN; i++) {
		zassert_equal(buf[i], CANARY_BYTE, "canary %s[%zu] corrupted: 0x%02X", name, i,
		              buf[i]);
	}
}

static void assert_all_canaries(const struct guarded_msg *m)
{
	assert_canary_buf(m->g0, "g0");
	assert_canary_buf(m->g1, "g1");
	assert_canary_buf(m->g2, "g2");
	assert_canary_buf(m->g3, "g3");
#ifndef PB_PARSER_NO_64BIT
	assert_canary_buf(m->g4, "g4");
#endif
	assert_canary_buf(m->g5, "g5");
	assert_canary_buf(m->g6, "g6");
	assert_canary_buf(m->sub.g0, "sub.g0");
	assert_canary_buf(m->sub.g1, "sub.g1");
	assert_canary_buf(m->g7, "g7");
}

static int guarded_sub_start(struct pb_parser_ctx *ctx, uint32_t tag,
                             enum pb_parser_wire_type wire_type, void *user_data)
{
	struct guarded_sub *s = (struct guarded_sub *)user_data;
	(void)wire_type;

	if (tag == 1U) {
		return pb_parser_set_varint(ctx, &s->val, sizeof(s->val));
	}
	return pb_parser_skip(ctx);
}

static int guarded_start(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, void *user_data)
{
	struct guarded_msg *m = (struct guarded_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &m->u8, sizeof(m->u8));
	case 2:
		return pb_parser_set_svarint(ctx, &m->s16, sizeof(m->s16));
	case 3:
		return pb_parser_set_fixed32(ctx, &m->f32, sizeof(m->f32));
#ifndef PB_PARSER_NO_64BIT
	case 4:
		return pb_parser_set_fixed64(ctx, &m->f64, sizeof(m->f64));
#endif
	case 5:
		return pb_parser_set_bytes(ctx, m->raw, sizeof(m->raw));
	case 6:
		return pb_parser_set_string(ctx, m->str, sizeof(m->str));
	case 7:
		return pb_parser_set_submessage(ctx, &m->sub_ctx);
	default:
		return pb_parser_skip(ctx);
	}
}

static void setup_guarded_parsers(struct pb_parser_ctx *ctx, struct guarded_msg *m)
{
	static const struct pb_parser_config sub_cfg = {
	        .start_field = guarded_sub_start,
	};
	static const struct pb_parser_config main_cfg = {
	        .start_field = guarded_start,
	};

	init_canaries(m);
	pb_parser_init(&m->sub_ctx, &sub_cfg, &m->sub);
	pb_parser_init(ctx, &main_cfg, m);
}

/*
 * Valid rich message exercising all field types at exact max capacities:
 *   field 1 (varint):   u8  = 255 (FF 01)                      -> 08 FF 01
 *   field 2 (svarint):  s16 = -32768 (zigzag 65535 -> FF FF 03)-> 10 FF FF 03
 *   field 3 (fixed32):  f32 = 0xDEADBEEF                       -> 1D EF BE AD DE
 *   field 5 (bytes[8]): 8 bytes {1..8}                         -> 2A 08 01 02 03 04 05 06 07 08
 *   field 6 (str[8]):   7 chars "abcdefg" (+ NUL)              -> 32 07 61 62 63 64 65 66 67
 *   field 7 (submsg):   sub.val = 42                           -> 3A 02 08 2A
 */
static const uint8_t valid_rich_wire[] = {
        0x08, 0xFF, 0x01, 0x10, 0xFF, 0xFF, 0x03, 0x1D, 0xEF, 0xBE, 0xAD, 0xDE,
        0x2A, 0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x32, 0x07,
        'a',  'b',  'c',  'd',  'e',  'f',  'g',  0x3A, 0x02, 0x08, 0x2A,
};

static uint32_t xorshift32(uint32_t *state)
{
	uint32_t x = *state;

	x ^= x << 13U;
	x ^= x >> 17U;
	x ^= x << 5U;
	*state = x;
	return x;
}

ZTEST_SUITE(pb_parser_corruption, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_corruption, test_canary_guards_no_oob_writes)
{
	struct guarded_msg msg;
	struct pb_parser_ctx ctx;

	setup_guarded_parsers(&ctx, &msg);

	/* 1) Max-capacity valid message must decode cleanly without touching canaries */
	zassert_equal(pb_parser_feed_buf(&ctx, valid_rich_wire, sizeof(valid_rich_wire)), 0,
	              "valid rich wire failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.u8, 255U, "u8 mismatch");
	zassert_equal(msg.s16, INT16_MIN, "s16 mismatch");
	zassert_equal(msg.f32, 0xDEADBEEFU, "f32 mismatch");
	zassert_equal(msg.raw[7], 8U, "raw[7] mismatch");
	zassert_str_equal(msg.str, "abcdefg", "str mismatch");
	zassert_equal(msg.sub.val, 42U, "sub.val mismatch");
	assert_all_canaries(&msg);

#ifndef PB_PARSER_NO_64BIT
	/* Fixed64 boundary write */
	const uint8_t f64_wire[] = {0x21, 0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01};

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, f64_wire, sizeof(f64_wire)), 0, "f64 failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "f64 finish failed");
	zassert_equal(msg.f64, 0x0102030405060708ULL, "f64 mismatch");
	assert_all_canaries(&msg);
#endif

	/* 2) Overflowing inputs must fail cleanly without corrupting any canary */
	const uint8_t u8_ovf[] = {0x08, 0xAC, 0x02};
	const uint8_t s16_ovf[] = {0x10, 0x80, 0x80, 0x04};
	const uint8_t raw_ovf[] = {0x2A, 0x09, 1, 2, 3, 4, 5, 6, 7, 8, 9};
	const uint8_t str_ovf[] = {0x32, 0x08, '1', '2', '3', '4', '5', '6', '7', '8'};

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, u8_ovf, sizeof(u8_ovf)), -EOVERFLOW, "u8 ovf");
	assert_all_canaries(&msg);

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, s16_ovf, sizeof(s16_ovf)), -EOVERFLOW, "s16 ovf");
	assert_all_canaries(&msg);

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, raw_ovf, sizeof(raw_ovf)), -ENOBUFS, "raw ovf");
	assert_all_canaries(&msg);

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, str_ovf, sizeof(str_ovf)), -ENOBUFS, "str ovf");
	assert_all_canaries(&msg);
}

ZTEST(pb_parser_corruption, test_truncation_at_every_offset)
{
	struct guarded_msg msg;
	struct pb_parser_ctx ctx;

	setup_guarded_parsers(&ctx, &msg);

	/* Raw mode: truncate at every prefix 1 .. len-1, verify canaries & clean recovery */
	for (size_t cut = 1U; cut < sizeof(valid_rich_wire); cut++) {
		pb_parser_reset(&ctx);
		int ret = pb_parser_feed_buf(&ctx, valid_rich_wire, cut);

		zassert_equal(ret, 0, "valid prefix %zu should not fail during feed", cut);
		(void)pb_parser_finish(&ctx);
		assert_all_canaries(&msg);

		/* Recovery with full message must always succeed */
		pb_parser_reset(&ctx);
		zassert_equal(pb_parser_feed_buf(&ctx, valid_rich_wire, sizeof(valid_rich_wire)), 0,
		              "recovery after cut %zu failed", cut);
		zassert_equal(pb_parser_finish(&ctx), 0, "recovery finish %zu failed", cut);
		zassert_equal(msg.sub.val, 42U, "recovered sub.val mismatch");
		assert_all_canaries(&msg);
	}

	/* Delimited mode: leading length + valid_rich_wire, truncate at every prefix */
	uint8_t delim_wire[1U + sizeof(valid_rich_wire)];

	delim_wire[0] = (uint8_t)sizeof(valid_rich_wire);
	memcpy(&delim_wire[1], valid_rich_wire, sizeof(valid_rich_wire));

	static const struct pb_parser_config sub_cfg = {
	        .start_field = guarded_sub_start,
	};
	static const struct pb_parser_config main_cfg = {
	        .start_field = guarded_start,
	};
	struct pb_parser_delimited_ctx dctx;

	init_canaries(&msg);
	pb_parser_init(&msg.sub_ctx, &sub_cfg, &msg.sub);
	pb_parser_delimited_init(&dctx, &main_cfg, &msg);

	for (size_t cut = 1U; cut < sizeof(delim_wire); cut++) {
		pb_parser_delimited_reset(&dctx);
		int ret = pb_parser_delimited_feed_buf(&dctx, delim_wire, cut);

		zassert_equal(ret, 0, "delimited prefix %zu must not complete early", cut);
		zassert_equal(pb_parser_delimited_finish(&dctx), -EBADMSG,
		              "truncated delimited frame %zu must fail finish", cut);
		assert_all_canaries(&msg);

		pb_parser_delimited_reset(&dctx);
		zassert_equal(pb_parser_delimited_feed_buf(&dctx, delim_wire, sizeof(delim_wire)),
		              PB_PARSER_FRAME_DONE, "delimited recovery %zu failed", cut);
		assert_all_canaries(&msg);
	}
}

ZTEST(pb_parser_corruption, test_systematic_bit_flips)
{
	struct guarded_msg msg;
	struct pb_parser_ctx ctx;
	uint8_t mutated[sizeof(valid_rich_wire)];

	setup_guarded_parsers(&ctx, &msg);

	/* Flip every single bit of valid_rich_wire one at a time */
	for (size_t i = 0U; i < sizeof(valid_rich_wire); i++) {
		for (uint8_t bit = 0U; bit < 8U; bit++) {
			memcpy(mutated, valid_rich_wire, sizeof(valid_rich_wire));
			mutated[i] ^= (uint8_t)(1U << bit);

			pb_parser_reset(&ctx);
			(void)pb_parser_feed_buf(&ctx, mutated, sizeof(mutated));
			(void)pb_parser_finish(&ctx);
			assert_all_canaries(&msg);
		}
	}

	/* Parser must still recover cleanly after all single-bit corruptions */
	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, valid_rich_wire, sizeof(valid_rich_wire)), 0,
	              "post-bitflip recovery failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "post-bitflip finish failed");
	zassert_equal(msg.f32, 0xDEADBEEFU, "post-bitflip f32 mismatch");
	assert_all_canaries(&msg);
}

ZTEST(pb_parser_corruption, test_seeded_random_fuzz_streams)
{
	struct guarded_msg msg;
	struct pb_parser_ctx ctx;
	struct pb_parser_delimited_ctx dctx;
	static const struct pb_parser_config sub_cfg = {
	        .start_field = guarded_sub_start,
	};
	static const struct pb_parser_config main_cfg = {
	        .start_field = guarded_start,
	};

	setup_guarded_parsers(&ctx, &msg);
	pb_parser_delimited_init(&dctx, &main_cfg, &msg);

	uint32_t rng = 0xC0FFEE42U;
	uint8_t fuzz_buf[64];

	for (size_t iter = 0U; iter < 256U; iter++) {
		size_t len = 1U + (xorshift32(&rng) % sizeof(fuzz_buf));

		for (size_t j = 0U; j < len; j++) {
			fuzz_buf[j] = (uint8_t)(xorshift32(&rng) & 0xFFU);
		}

		/* Fuzz externally framed parser */
		pb_parser_reset(&ctx);
		(void)pb_parser_feed_buf(&ctx, fuzz_buf, len);
		(void)pb_parser_finish(&ctx);
		assert_all_canaries(&msg);

		/* Fuzz length-delimited parser */
		pb_parser_delimited_reset(&dctx);
		for (size_t j = 0U; j < len; j++) {
			int ret = pb_parser_delimited_feed(&dctx, fuzz_buf[j]);

			if (ret < 0) {
				/* Sticky error must hold on next byte */
				zassert_equal(pb_parser_delimited_feed(&dctx, 0x00U), ret,
				              "delimited sticky error broken on iter %zu", iter);
				break;
			}
		}
		(void)pb_parser_delimited_finish(&dctx);
		assert_all_canaries(&msg);
	}

	/* Verify clean decode after 256 random fuzz streams */
	pb_parser_init(&msg.sub_ctx, &sub_cfg, &msg.sub);
	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, valid_rich_wire, sizeof(valid_rich_wire)), 0,
	              "post-fuzz recovery failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "post-fuzz finish failed");
	zassert_str_equal(msg.str, "abcdefg", "post-fuzz str mismatch");
	assert_all_canaries(&msg);
}
