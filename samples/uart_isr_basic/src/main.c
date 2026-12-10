/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/k_pb_parser.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

struct telemetry_msg {
	uint32_t device_id;
	int32_t temperature_mc;
	char status[16];
	bool has_device_id;
	bool has_temperature;
	bool has_status;
};

static int on_start_field(struct pb_parser_ctx *ctx, uint32_t tag,
                          enum pb_parser_wire_type wire_type, void *user_data)
{
	struct telemetry_msg *msg = (struct telemetry_msg *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &msg->device_id, sizeof(msg->device_id));
	case 2:
		return pb_parser_set_svarint(ctx, &msg->temperature_mc,
		                             sizeof(msg->temperature_mc));
	case 3:
		return pb_parser_set_string(ctx, msg->status, sizeof(msg->status));
	default:
		return pb_parser_skip(ctx);
	}
}

static void on_end_field(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, size_t bytes_decoded, void *user_data)
{
	struct telemetry_msg *msg = (struct telemetry_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 1U) {
		msg->has_device_id = true;
	} else if (tag == 2U) {
		msg->has_temperature = true;
	} else if (tag == 3U) {
		msg->has_status = true;
	}
}

int main(void)
{
	/*
	 * Delimited Protobuf frame (length = 9 bytes, 10 bytes with leading length varint):
	 *   field 1 (varint):  device_id = 42       -> 08 2A
	 *   field 2 (svarint): temp_mc   = -250     -> 10 F3 03
	 *   field 3 (string):  status    = "OK"     -> 1A 02 4F 4B
	 */
	static const uint8_t uart_rx_stream[] = {
	        0x09, 0x08, 0x2A, 0x10, 0xF3, 0x03, 0x1A, 0x02, 0x4F, 0x4B,
	};

	struct telemetry_msg msg = {0};
	struct k_pb_parser_delimited_ctx kdctx;
	static const struct pb_parser_config cfg = {
	        .start_field = on_start_field,
	        .end_field = on_end_field,
	};

	int ret = k_pb_parser_delimited_init(&kdctx, &cfg, &msg);

	if (ret != 0) {
		printk("Init failed: %d\n", ret);
		return ret;
	}

	for (size_t i = 0U; i < sizeof(uart_rx_stream); i++) {
		ret = k_pb_parser_delimited_feed(&kdctx, uart_rx_stream[i]);

		if (ret == PB_PARSER_FRAME_DONE) {
			printk("Decoded frame: id=%u temp_mc=%d status=\"%s\"\n", msg.device_id,
			       msg.temperature_mc, msg.status);
		} else if (ret < 0) {
			printk("Parse error: %d\n", ret);
			k_pb_parser_delimited_reset(&kdctx);
		}
	}

	return 0;
}
