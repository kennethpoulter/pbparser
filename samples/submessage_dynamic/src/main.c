/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Dynamically allocated submessage — normal decode and error cleanup.
 */

#include <pbparser/pb_parser.h>
#include <stdlib.h>
#include <zephyr/sys/printk.h>

struct device_info {
	uint32_t hw_rev;
	char model[16];
};

struct envelope_msg {
	uint32_t id;
	struct device_info *info;
	struct pb_parser_ctx *info_ctx;
};

static void envelope_free(struct envelope_msg *env)
{
	free(env->info_ctx);
	free(env->info);
	env->info_ctx = NULL;
	env->info = NULL;
}

static int on_info_start(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, void *user_data)
{
	struct device_info *info = (struct device_info *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &info->hw_rev, sizeof(info->hw_rev));
	case 2:
		return pb_parser_set_string(ctx, info->model, sizeof(info->model));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_envelope_start(struct pb_parser_ctx *ctx, uint32_t tag,
                             enum pb_parser_wire_type wire_type, void *user_data)
{
	struct envelope_msg *env = (struct envelope_msg *)user_data;
	static const struct pb_parser_config info_cfg = {
	        .start_field = on_info_start,
	};
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &env->id, sizeof(env->id));
	case 2:
		if (wire_type != PB_PARSER_WT_STRING) {
			return -EINVAL;
		}
		if (env->info == NULL) {
			env->info = calloc(1U, sizeof(*env->info));
			env->info_ctx = calloc(1U, sizeof(*env->info_ctx));
			if ((env->info == NULL) || (env->info_ctx == NULL)) {
				envelope_free(env);
				return -ENOMEM;
			}
			pb_parser_init(env->info_ctx, &info_cfg, env->info);
		}
		return pb_parser_set_submessage(ctx, env->info_ctx);
	default:
		return pb_parser_skip(ctx);
	}
}

int main(void)
{
	static const struct pb_parser_config env_cfg = {
	        .start_field = on_envelope_start,
	};

	/* 1) Normal valid message: id=1, info={hw_rev=3, model="revC"} */
	static const uint8_t valid_wire[] = {
	        0x08, 0x01, 0x12, 0x08, 0x08, 0x03, 0x12, 0x04, 'r', 'e', 'v', 'C',
	};

	/* 2) Malformed submessage: info.model length=20 (> 16-byte buffer -> -ENOBUFS) */
	static const uint8_t bad_wire[] = {
	        0x08, 0x02, 0x12, 0x04, 0x12, 0x14, 'X', 'Y',
	};

	struct envelope_msg env = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&ctx, &env_cfg, &env);

	/* Case 1: Normal decode */
	int ret = pb_parser_feed_buf(&ctx, valid_wire, sizeof(valid_wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}
	if ((ret == 0) && (env.info != NULL)) {
		printk("Dynamic submessage OK: id=%u hw_rev=%u model=\"%s\"\n", env.id,
		       env.info->hw_rev, env.info->model);
	}
	envelope_free(&env);

	/* Case 2: Error inside dynamically allocated submessage -> cleanup & free */
	pb_parser_reset(&ctx);
	env.id = 0U;
	ret = pb_parser_feed_buf(&ctx, bad_wire, sizeof(bad_wire));
	if (ret < 0) {
		printk("Dynamic submessage error (%d) caught; freeing heap allocations\n", ret);
		envelope_free(&env);
		pb_parser_reset(&ctx);
	}

	return 0;
}
