/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>
#include <stdlib.h>
#include <zephyr/ztest.h>

struct child_msg {
	uint32_t code;
	char name[12];
};

struct parent_msg {
	uint32_t id;
	struct child_msg static_child;
	struct pb_parser_ctx static_child_ctx;
	struct child_msg *heap_child;
	struct pb_parser_ctx *heap_child_ctx;
	bool static_done;
	bool heap_done;
};

static int child_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       void *user_data)
{
	struct child_msg *c = (struct child_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &c->code, sizeof(c->code));
	case 2:
		return pb_parser_set_string(ctx, c->name, sizeof(c->name));
	case 4:
		/* Self-reference must be rejected with -EINVAL */
		return pb_parser_set_submessage(ctx, ctx);
	case 5: {
		/* Uninitialized sub_ctx must be rejected with -EINVAL */
		static struct pb_parser_ctx uninit_ctx;

		return pb_parser_set_submessage(ctx, &uninit_ctx);
	}
	default:
		return pb_parser_skip(ctx);
	}
}

static int parent_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        void *user_data)
{
	struct parent_msg *p = (struct parent_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &p->id, sizeof(p->id));
	case 2:
		return pb_parser_set_submessage(ctx, &p->static_child_ctx);
	case 3: {
		if (p->heap_child == NULL) {
			p->heap_child = calloc(1U, sizeof(*p->heap_child));
			p->heap_child_ctx = calloc(1U, sizeof(*p->heap_child_ctx));
			if ((p->heap_child == NULL) || (p->heap_child_ctx == NULL)) {
				return -ENOMEM;
			}
			const struct pb_parser_config child_cfg = {
			        .start_field = child_start,
			};
			pb_parser_init(p->heap_child_ctx, &child_cfg, p->heap_child);
		}
		return pb_parser_set_submessage(ctx, p->heap_child_ctx);
	}
	case 4:
		/* Self-reference must be rejected with -EINVAL */
		return pb_parser_set_submessage(ctx, ctx);
	case 5: {
		/* Uninitialized sub_ctx must be rejected with -EINVAL */
		static struct pb_parser_ctx uninit_ctx;

		return pb_parser_set_submessage(ctx, &uninit_ctx);
	}
	default:
		return pb_parser_skip(ctx);
	}
}

static void parent_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                       size_t bytes_decoded, void *user_data)
{
	struct parent_msg *p = (struct parent_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 2U) {
		p->static_done = true;
	} else if (tag == 3U) {
		p->heap_done = true;
	}
}

ZTEST_SUITE(pb_parser_submessage, NULL, NULL, NULL, NULL, NULL);

ZTEST(pb_parser_submessage, test_static_and_heap_submessages)
{
	/*
	 * field 1 (varint): id = 7                       -> 08 07
	 * field 2 (static submessage, len=7):
	 *   child.code = 100 (08 64), child.name = "abc" (12 03 61 62 63)
	 * field 3 (heap submessage, len=6):
	 *   child.code = 200 (08 C8 01), child.name = "Z" (12 01 5A)
	 */
	const uint8_t wire[] = {
	        0x08, 0x07, 0x12, 0x07, 0x08, 0x64, 0x12, 0x03, 'a', 'b',
	        'c',  0x1A, 0x06, 0x08, 0xC8, 0x01, 0x12, 0x01, 'Z',
	};

	struct parent_msg parent = {0};
	const struct pb_parser_config static_child_cfg = {
	        .start_field = child_start,
	};
	zassert_equal(
	        pb_parser_init(&parent.static_child_ctx, &static_child_cfg, &parent.static_child),
	        0, "child init failed");

	struct pb_parser_ctx ctx;
	const struct pb_parser_config parent_cfg = {
	        .start_field = parent_start,
	        .end_field = parent_end,
	};

	zassert_equal(pb_parser_init(&ctx, &parent_cfg, &parent), 0, "parent init failed");
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), 0, "feed failed");
	zassert_equal(pb_parser_finish(&ctx), 0, "finish failed");

	zassert_equal(parent.id, 7U, "parent id mismatch");
	zassert_true(parent.static_done, "static submessage end_field not called");
	zassert_equal(parent.static_child.code, 100U, "static child code mismatch");
	zassert_str_equal(parent.static_child.name, "abc", "static child name mismatch");

	zassert_true(parent.heap_done, "heap submessage end_field not called");
	zassert_not_null(parent.heap_child, "heap child not allocated");
	zassert_equal(parent.heap_child->code, 200U, "heap child code mismatch");
	zassert_str_equal(parent.heap_child->name, "Z", "heap child name mismatch");

	free(parent.heap_child_ctx);
	free(parent.heap_child);
}

ZTEST(pb_parser_submessage, test_truncated_submessage_fails)
{
	/* field 2 (static submessage, len=2): starts varint 08 80 (truncated!) */
	const uint8_t wire[] = {0x12, 0x02, 0x08, 0x80};

	struct parent_msg parent = {0};
	const struct pb_parser_config child_cfg = {
	        .start_field = child_start,
	};
	pb_parser_init(&parent.static_child_ctx, &child_cfg, &parent.static_child);

	struct pb_parser_ctx ctx;
	const struct pb_parser_config parent_cfg = {
	        .start_field = parent_start,
	};

	pb_parser_init(&ctx, &parent_cfg, &parent);
	zassert_equal(pb_parser_feed_buf(&ctx, wire, sizeof(wire)), -EBADMSG,
	              "expected -EBADMSG for truncated submessage");
}

ZTEST(pb_parser_submessage, test_empty_and_invalid_submessages)
{
	/* field 2 (empty static submessage, len=0): 12 00 */
	const uint8_t empty_sub[] = {0x12, 0x00};
	/* field 4 (self-reference): 22 00 */
	const uint8_t self_ref[] = {0x22, 0x00};
	/* field 5 (uninitialized sub_ctx): 2A 00 */
	const uint8_t uninit_sub[] = {0x2A, 0x00};

	struct parent_msg parent = {0};
	const struct pb_parser_config child_cfg = {
	        .start_field = child_start,
	};
	pb_parser_init(&parent.static_child_ctx, &child_cfg, &parent.static_child);

	struct pb_parser_ctx ctx;
	const struct pb_parser_config parent_cfg = {
	        .start_field = parent_start,
	        .end_field = parent_end,
	};

	pb_parser_init(&ctx, &parent_cfg, &parent);
	zassert_equal(pb_parser_feed_buf(&ctx, empty_sub, sizeof(empty_sub)), 0,
	              "empty submessage should succeed");
	zassert_true(parent.static_done, "end_field should fire for empty submessage");

#if PB_PARSER_RUNTIME_CHECKS
	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, self_ref, sizeof(self_ref)), -EINVAL,
	              "self-referential sub_ctx must fail with -EINVAL");

	pb_parser_reset(&ctx);
	zassert_equal(pb_parser_feed_buf(&ctx, uninit_sub, sizeof(uninit_sub)), -EINVAL,
	              "uninitialized sub_ctx must fail with -EINVAL");
#else
	(void)self_ref;
	(void)uninit_sub;
#endif
}
