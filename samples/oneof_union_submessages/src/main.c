/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Protobuf `oneof` message using a C union of submessages and a
 * nanopb-style `which_submessage` discriminator.
 */

#include <pbparser/pb_parser.h>
#include <string.h>
#include <zephyr/sys/printk.h>

enum command_which {
	COMMAND_WHICH_NONE = 0,
	COMMAND_WHICH_SET_MOTOR = 2,
	COMMAND_WHICH_SET_LED = 3,
};

struct motor_cmd {
	int32_t rpm;
	uint32_t ramp_ms;
};

struct led_cmd {
	uint8_t r;
	uint8_t g;
	uint8_t b;
};

struct command_msg {
	uint32_t seq;
	enum command_which which_submessage;
	union {
		struct motor_cmd motor;
		struct led_cmd led;
	} sub;
	struct pb_parser_ctx sub_ctx;
};

static int on_motor_start(struct pb_parser_ctx *ctx, uint32_t tag,
                          enum pb_parser_wire_type wire_type, void *user_data)
{
	struct motor_cmd *m = (struct motor_cmd *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_svarint(ctx, &m->rpm, sizeof(m->rpm));
	case 2:
		return pb_parser_set_varint(ctx, &m->ramp_ms, sizeof(m->ramp_ms));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_led_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        void *user_data)
{
	struct led_cmd *l = (struct led_cmd *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &l->r, sizeof(l->r));
	case 2:
		return pb_parser_set_varint(ctx, &l->g, sizeof(l->g));
	case 3:
		return pb_parser_set_varint(ctx, &l->b, sizeof(l->b));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_command_start(struct pb_parser_ctx *ctx, uint32_t tag,
                            enum pb_parser_wire_type wire_type, void *user_data)
{
	struct command_msg *cmd = (struct command_msg *)user_data;
	static const struct pb_parser_config motor_cfg = {
	        .start_field = on_motor_start,
	};
	static const struct pb_parser_config led_cfg = {
	        .start_field = on_led_start,
	};
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &cmd->seq, sizeof(cmd->seq));
	case COMMAND_WHICH_SET_MOTOR:
		if (wire_type != PB_PARSER_WT_STRING) {
			return -EINVAL;
		}
		/* Clear union if switching away from a different oneof branch */
		if (cmd->which_submessage != COMMAND_WHICH_SET_MOTOR) {
			memset(&cmd->sub, 0, sizeof(cmd->sub));
			cmd->which_submessage = COMMAND_WHICH_NONE;
		}
		pb_parser_init(&cmd->sub_ctx, &motor_cfg, &cmd->sub.motor);
		return pb_parser_set_submessage(ctx, &cmd->sub_ctx);
	case COMMAND_WHICH_SET_LED:
		if (wire_type != PB_PARSER_WT_STRING) {
			return -EINVAL;
		}
		if (cmd->which_submessage != COMMAND_WHICH_SET_LED) {
			memset(&cmd->sub, 0, sizeof(cmd->sub));
			cmd->which_submessage = COMMAND_WHICH_NONE;
		}
		pb_parser_init(&cmd->sub_ctx, &led_cfg, &cmd->sub.led);
		return pb_parser_set_submessage(ctx, &cmd->sub_ctx);
	default:
		return pb_parser_skip(ctx);
	}
}

static void on_command_end(struct pb_parser_ctx *ctx, uint32_t tag,
                           enum pb_parser_wire_type wire_type, size_t bytes_decoded,
                           void *user_data)
{
	struct command_msg *cmd = (struct command_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if ((tag == COMMAND_WHICH_SET_MOTOR) || (tag == COMMAND_WHICH_SET_LED)) {
		cmd->which_submessage = (enum command_which)tag;
	}
}

int main(void)
{
	/*
	 * Message 1: seq=1, oneof=set_motor{rpm=-500 (zigzag 999 -> E7 07), ramp_ms=250 (FA 01)}
	 * Message 2: seq=2, oneof=set_led{r=255 (FF 01), g=128 (80 01), b=64 (40)}
	 */
	static const uint8_t motor_wire[] = {
	        0x08, 0x01, 0x12, 0x06, 0x08, 0xE7, 0x07, 0x10, 0xFA, 0x01,
	};
	static const uint8_t led_wire[] = {
	        0x08, 0x02, 0x1A, 0x08, 0x08, 0xFF, 0x01, 0x10, 0x80, 0x01, 0x18, 0x40,
	};

	static const struct pb_parser_config cmd_cfg = {
	        .start_field = on_command_start,
	        .end_field = on_command_end,
	};

	struct command_msg cmd = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&ctx, &cmd_cfg, &cmd);

	/* Decode motor command */
	int ret = pb_parser_feed_buf(&ctx, motor_wire, sizeof(motor_wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}
	if ((ret == 0) && (cmd.which_submessage == COMMAND_WHICH_SET_MOTOR)) {
		printk("Oneof MOTOR OK: seq=%u rpm=%d ramp_ms=%u\n", cmd.seq, cmd.sub.motor.rpm,
		       cmd.sub.motor.ramp_ms);
	} else {
		printk("Oneof MOTOR failed: %d\n", ret);
		return (ret != 0) ? ret : -EBADMSG;
	}

	/* Decode LED command (reusing same struct, switching oneof union) */
	pb_parser_reset(&ctx);
	ret = pb_parser_feed_buf(&ctx, led_wire, sizeof(led_wire));
	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}
	if ((ret == 0) && (cmd.which_submessage == COMMAND_WHICH_SET_LED)) {
		printk("Oneof LED OK: seq=%u rgb=(%u,%u,%u)\n", cmd.seq, cmd.sub.led.r,
		       cmd.sub.led.g, cmd.sub.led.b);
	} else {
		printk("Oneof LED failed: %d\n", ret);
		return (ret != 0) ? ret : -EBADMSG;
	}

	return 0;
}
