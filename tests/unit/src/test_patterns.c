/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Nanopb-inspired pattern tests: oneof union submessages (including overwrite),
 * repeated static submessages (with overflow), and repeated dynamic submessages.
 */

#include <pbparser/pb_parser.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/ztest.h>

/* ---- Oneof union submessage test ---- */

enum which_choice {
	WHICH_NONE = 0,
	WHICH_A = 1,
	WHICH_B = 2,
};

struct sub_a {
	uint32_t x;
};

struct sub_b {
	int32_t y;
	char tag_str[8];
};

struct oneof_msg {
	enum which_choice which_sub;
	union {
		struct sub_a a;
		struct sub_b b;
	} sub;
	struct pb_parser_ctx sub_ctx;
};

static int sub_a_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                       void *user_data)
{
	struct sub_a *a = (struct sub_a *)user_data;
	(void)wt;

	return (tag == 1U) ? pb_parser_set_varint(ctx, &a->x, sizeof(a->x)) : pb_parser_skip(ctx);
}

static int sub_b_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                       void *user_data)
{
	struct sub_b *b = (struct sub_b *)user_data;
	(void)wt;

	if (tag == 1U) {
		return pb_parser_set_svarint(ctx, &b->y, sizeof(b->y));
	}
	if (tag == 2U) {
		return pb_parser_set_string(ctx, b->tag_str, sizeof(b->tag_str));
	}
	return pb_parser_skip(ctx);
}

static int oneof_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                       void *user_data)
{
	struct oneof_msg *m = (struct oneof_msg *)user_data;
	static const struct pb_parser_config a_cfg = {.start_field = sub_a_start};
	static const struct pb_parser_config b_cfg = {.start_field = sub_b_start};
	(void)wt;

	if (tag == WHICH_A) {
		if (m->which_sub != WHICH_A) {
			memset(&m->sub, 0, sizeof(m->sub));
			m->which_sub = WHICH_NONE;
		}
		pb_parser_init(&m->sub_ctx, &a_cfg, &m->sub.a);
		return pb_parser_set_submessage(ctx, &m->sub_ctx);
	}
	if (tag == WHICH_B) {
		if (m->which_sub != WHICH_B) {
			memset(&m->sub, 0, sizeof(m->sub));
			m->which_sub = WHICH_NONE;
		}
		pb_parser_init(&m->sub_ctx, &b_cfg, &m->sub.b);
		return pb_parser_set_submessage(ctx, &m->sub_ctx);
	}
	return pb_parser_skip(ctx);
}

static void oneof_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                      size_t bytes_decoded, void *user_data)
{
	struct oneof_msg *m = (struct oneof_msg *)user_data;
	(void)ctx;
	(void)wt;
	(void)bytes_decoded;

	if ((tag == WHICH_A) || (tag == WHICH_B)) {
		m->which_sub = (enum which_choice)tag;
	}
}

/* ---- Repeated submessage test (static + dynamic) ---- */

struct rep_item {
	uint32_t val;
};

struct rep_static_msg {
	struct rep_item items[2];
	size_t count;
	struct pb_parser_ctx item_ctx;
};

struct rep_dyn_msg {
	struct rep_item *items;
	size_t count;
	size_t cap;
	struct pb_parser_ctx item_ctx;
};

static int rep_item_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                          void *user_data)
{
	struct rep_item *it = (struct rep_item *)user_data;
	(void)wt;

	return (tag == 1U) ? pb_parser_set_varint(ctx, &it->val, sizeof(it->val)) :
	                     pb_parser_skip(ctx);
}

static int rep_static_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                            void *user_data)
{
	struct rep_static_msg *m = (struct rep_static_msg *)user_data;
	static const struct pb_parser_config item_cfg = {.start_field = rep_item_start};
	(void)wt;

	if (tag != 1U) {
		return pb_parser_skip(ctx);
	}
	if (m->count >= ARRAY_SIZE(m->items)) {
		return -ENOBUFS;
	}
	pb_parser_init(&m->item_ctx, &item_cfg, &m->items[m->count]);
	return pb_parser_set_submessage(ctx, &m->item_ctx);
}

static void rep_static_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                           size_t bytes_decoded, void *user_data)
{
	struct rep_static_msg *m = (struct rep_static_msg *)user_data;
	(void)ctx;
	(void)wt;
	(void)bytes_decoded;

	if (tag == 1U) {
		m->count++;
	}
}

static int rep_dyn_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                         void *user_data)
{
	struct rep_dyn_msg *m = (struct rep_dyn_msg *)user_data;
	static const struct pb_parser_config item_cfg = {.start_field = rep_item_start};
	(void)wt;

	if (tag != 1U) {
		return pb_parser_skip(ctx);
	}
	if (m->count == m->cap) {
		size_t next = (m->cap == 0U) ? 1U : (m->cap * 2U);
		struct rep_item *grown = realloc(m->items, next * sizeof(*m->items));

		if (grown == NULL) {
			return -ENOMEM;
		}
		m->items = grown;
		m->cap = next;
	}
	m->items[m->count].val = 0U;
	pb_parser_init(&m->item_ctx, &item_cfg, &m->items[m->count]);
	return pb_parser_set_submessage(ctx, &m->item_ctx);
}

static void rep_dyn_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wt,
                        size_t bytes_decoded, void *user_data)
{
	struct rep_dyn_msg *m = (struct rep_dyn_msg *)user_data;
	(void)ctx;
	(void)wt;
	(void)bytes_decoded;

	if (tag == 1U) {
		m->count++;
	}
}

ZTEST_SUITE(pb_parser_patterns, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_patterns, test_oneof_union_overwrite_in_same_message)
{
	/*
	 * Single message containing BOTH oneof branches sequentially:
	 *   branch A (field 1): x=99 (0A 02 08 63)
	 *   branch B (field 2): y=-7 (zigzag 13 = 0x0D), tag_str="hi" (12 06 08 0D 12 02 68 69)
	 * Last-one-wins per Protobuf spec; union must cleanly switch to WHICH_B.
	 */
	const uint8_t wire[] = {
	        0x0A, 0x02, 0x08, 0x63, 0x12, 0x06, 0x08, 0x0D, 0x12, 0x02, 'h', 'i',
	};

	struct oneof_msg msg = {0};
	struct pb_parser_ctx ctx;
	static const struct pb_parser_config cfg = {
	        .start_field = oneof_start,
	        .end_field = oneof_end,
	};

	pb_parser_init(&ctx, &cfg, &msg);
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(msg.which_sub, WHICH_B, "last oneof branch should win");
	zassert_equal(msg.sub.b.y, -7, "sub_b.y mismatch");
	zassert_str_equal(msg.sub.b.tag_str, "hi", "sub_b.tag_str mismatch");
}

ZTEST(pb_parser_patterns, test_repeated_static_and_dynamic_submessages)
{
	/* 3 repeated items on field 1: {val=10}, {val=20}, {val=30} */
	const uint8_t wire[] = {
	        0x0A, 0x02, 0x08, 0x0A, 0x0A, 0x02, 0x08, 0x14, 0x0A, 0x02, 0x08, 0x1E,
	};

	/* Static array of size 2 must fail with -ENOBUFS on 3rd item */
	struct rep_static_msg smsg = {0};
	struct pb_parser_ctx sctx;
	static const struct pb_parser_config scfg = {
	        .start_field = rep_static_start,
	        .end_field = rep_static_end,
	};

	pb_parser_init(&sctx, &scfg, &smsg);
	zassert_equal(pb_parser_feed_buf(&sctx, wire, sizeof(wire)), -ENOBUFS,
	              "static array overflow must return -ENOBUFS");
	zassert_equal(smsg.count, 2U, "first 2 items should have decoded");
	zassert_equal(smsg.items[0].val, 10U, "item 0 mismatch");
	zassert_equal(smsg.items[1].val, 20U, "item 1 mismatch");

	/* Dynamic realloc array grows 0 -> 1 -> 2 -> 4 and decodes all 3 */
	struct rep_dyn_msg dmsg = {0};
	struct pb_parser_ctx dctx;
	static const struct pb_parser_config dcfg = {
	        .start_field = rep_dyn_start,
	        .end_field = rep_dyn_end,
	};

	pb_parser_init(&dctx, &dcfg, &dmsg);
	zassert_equal(pb_parser_feed_buf(&dctx, wire, sizeof(wire)), 0, "dynamic feed failed");
	zassert_equal(pb_parser_finish(&dctx), 0, "dynamic finish failed");
	zassert_equal(dmsg.count, 3U, "expected 3 dynamic items");
	zassert_equal(dmsg.items[0].val, 10U, "dyn item 0");
	zassert_equal(dmsg.items[1].val, 20U, "dyn item 1");
	zassert_equal(dmsg.items[2].val, 30U, "dyn item 2");

	free(dmsg.items);
}
