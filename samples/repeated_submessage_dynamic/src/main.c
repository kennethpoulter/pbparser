/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Repeated submessages backed by dynamic realloc() growth.
 */

#include <pbparser/pb_parser.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/sys/printk.h>

#define MAX_READINGS 32U

struct sensor_reading {
	uint32_t channel;
	int32_t value;
};

struct batch_msg {
	struct sensor_reading *items;
	size_t count;
	size_t capacity;
	struct pb_parser_ctx item_ctx;
};

static void batch_free(struct batch_msg *batch)
{
	free(batch->items);
	batch->items = NULL;
	batch->count = 0U;
	batch->capacity = 0U;
}

static int on_reading_start(struct pb_parser_ctx *ctx, uint32_t tag,
                            enum pb_parser_wire_type wire_type, void *user_data)
{
	struct sensor_reading *r = (struct sensor_reading *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &r->channel, sizeof(r->channel));
	case 2:
		return pb_parser_set_svarint(ctx, &r->value, sizeof(r->value));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_batch_start(struct pb_parser_ctx *ctx, uint32_t tag,
                          enum pb_parser_wire_type wire_type, void *user_data)
{
	struct batch_msg *batch = (struct batch_msg *)user_data;
	static const struct pb_parser_config item_cfg = {
	        .start_field = on_reading_start,
	};
	(void)wire_type;

	if (tag != 1U) {
		return pb_parser_skip(ctx);
	}

	if (wire_type != PB_PARSER_WT_STRING) {
		return -EINVAL;
	}

	if (batch->count >= MAX_READINGS) {
		return -ENOBUFS;
	}

	if (batch->count == batch->capacity) {
		size_t new_cap = (batch->capacity == 0U) ? 2U : (batch->capacity * 2U);

		if (new_cap > MAX_READINGS) {
			new_cap = MAX_READINGS;
		}
		struct sensor_reading *grown =
		        realloc(batch->items, new_cap * sizeof(*batch->items));

		if (grown == NULL) {
			return -ENOMEM;
		}
		batch->items = grown;
		batch->capacity = new_cap;
	}

	struct sensor_reading *slot = &batch->items[batch->count];

	memset(slot, 0, sizeof(*slot));
	pb_parser_init(&batch->item_ctx, &item_cfg, slot);
	return pb_parser_set_submessage(ctx, &batch->item_ctx);
}

static void on_batch_end(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, size_t bytes_decoded, void *user_data)
{
	struct batch_msg *batch = (struct batch_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 1U) {
		batch->count++;
	}
}

int main(void)
{
	/*
	 * 3 repeated sensor_reading submessages on field 1 (triggers realloc 0 -> 2 -> 4):
	 *   item 0: ch=1, val=10   (zigzag 20 = 0x14) -> 0A 04 08 01 10 14
	 *   item 1: ch=2, val=-5   (zigzag  9 = 0x09) -> 0A 04 08 02 10 09
	 *   item 2: ch=3, val=42   (zigzag 84 = 0x54) -> 0A 04 08 03 10 54
	 */
	static const uint8_t wire[] = {
	        0x0A, 0x04, 0x08, 0x01, 0x10, 0x14, 0x0A, 0x04, 0x08,
	        0x02, 0x10, 0x09, 0x0A, 0x04, 0x08, 0x03, 0x10, 0x54,
	};

	static const struct pb_parser_config batch_cfg = {
	        .start_field = on_batch_start,
	        .end_field = on_batch_end,
	};

	struct batch_msg batch = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&ctx, &batch_cfg, &batch);

	int ret = pb_parser_feed_buf(&ctx, wire, sizeof(wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}

	if (ret == 0) {
		printk("Repeated dynamic OK: count=%zu cap=%zu\n", batch.count, batch.capacity);
		for (size_t i = 0U; i < batch.count; i++) {
			printk("  [%zu] ch=%u val=%d\n", i, batch.items[i].channel,
			       batch.items[i].value);
		}
	} else {
		printk("Repeated dynamic failed: %d\n", ret);
	}

	batch_free(&batch);
	return ret;
}
