/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Dynamically allocated string/bytes fields — normal decode and error cleanup.
 */

#include <pbparser/pb_parser.h>
#include <stdlib.h>
#include <zephyr/sys/printk.h>

#define MAX_TITLE_CAP 16U
#define MAX_PAYLOAD_CAP 16U

struct blob_msg {
	char *title;
	uint8_t *payload;
	size_t payload_len;
};

static void blob_free(struct blob_msg *msg)
{
	free(msg->title);
	free(msg->payload);
	msg->title = NULL;
	msg->payload = NULL;
	msg->payload_len = 0U;
}

static int on_blob_start(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, void *user_data)
{
	struct blob_msg *msg = (struct blob_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		if (wire_type != PB_PARSER_WT_STRING) {
			return -EINVAL;
		}
		if (msg->title == NULL) {
			msg->title = calloc(1U, MAX_TITLE_CAP);
			if (msg->title == NULL) {
				return -ENOMEM;
			}
		}
		return pb_parser_set_string(ctx, msg->title, MAX_TITLE_CAP);
	case 2:
		if (wire_type != PB_PARSER_WT_STRING) {
			return -EINVAL;
		}
		if (msg->payload == NULL) {
			msg->payload = calloc(1U, MAX_PAYLOAD_CAP);
			if (msg->payload == NULL) {
				return -ENOMEM;
			}
		}
		return pb_parser_set_bytes(ctx, msg->payload, MAX_PAYLOAD_CAP);
	default:
		return pb_parser_skip(ctx);
	}
}

static void on_blob_end(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        size_t bytes_decoded, void *user_data)
{
	struct blob_msg *msg = (struct blob_msg *)user_data;
	(void)ctx;
	(void)wire_type;

	if (tag == 2U) {
		msg->payload_len = bytes_decoded;
	}
}

int main(void)
{
	static const struct pb_parser_config cfg = {
	        .start_field = on_blob_start,
	        .end_field = on_blob_end,
	};

	/* 1) Normal message: title="hello", payload={DE, AD, BE, EF} */
	static const uint8_t valid_wire[] = {
	        0x0A, 0x05, 'h', 'e', 'l', 'l', 'o', 0x12, 0x04, 0xDE, 0xAD, 0xBE, 0xEF,
	};

	/* 2) Error message: title="ok", payload length=32 (> MAX_PAYLOAD_CAP -> -ENOBUFS) */
	static const uint8_t bad_wire[] = {
	        0x0A, 0x02, 'o', 'k', 0x12, 0x20, 0xAA, 0xBB,
	};

	struct blob_msg msg = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&ctx, &cfg, &msg);

	/* Case 1: Normal decode */
	int ret = pb_parser_feed_buf(&ctx, valid_wire, sizeof(valid_wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}
	if ((ret == 0) && (msg.title != NULL) && (msg.payload != NULL) && (msg.payload_len > 0U)) {
		printk("Dynamic string/bytes OK: title=\"%s\" payload_len=%zu first=0x%02X\n",
		       msg.title, msg.payload_len, msg.payload[0]);
	}
	blob_free(&msg);

	/* Case 2: Size overflow -> cleanup and free partially allocated fields */
	pb_parser_reset(&ctx);
	ret = pb_parser_feed_buf(&ctx, bad_wire, sizeof(bad_wire));
	if (ret < 0) {
		printk("Dynamic bytes overflow (%d) caught; freeing heap buffers\n", ret);
		blob_free(&msg);
		pb_parser_reset(&ctx);
	}

	return 0;
}
