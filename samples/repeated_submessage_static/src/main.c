/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Repeated submessages decoded into a fixed stack-allocated array.
 */

#include <pbparser/pb_parser.h>
#include <string.h>
#include <zephyr/sys/printk.h>

#define MAX_WAYPOINTS 4U

struct waypoint {
	uint32_t id;
	int32_t alt_m;
};

struct route_msg {
	struct waypoint points[MAX_WAYPOINTS];
	size_t count;
	struct pb_parser_ctx point_ctx;
};

static int on_waypoint_start(struct pb_parser_ctx *ctx, uint32_t tag,
                             enum pb_parser_wire_type wire_type, void *user_data)
{
	struct waypoint *wp = (struct waypoint *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &wp->id, sizeof(wp->id));
	case 2:
		return pb_parser_set_svarint(ctx, &wp->alt_m, sizeof(wp->alt_m));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_route_start(struct pb_parser_ctx *ctx, uint32_t tag,
                          enum pb_parser_wire_type wire_type, void *user_data)
{
	struct route_msg *route = (struct route_msg *)user_data;
	static const struct pb_parser_config wp_cfg = {
	        .start_field = on_waypoint_start,
	};
	(void)wire_type;

	if (tag != 1U) {
		return pb_parser_skip(ctx);
	}

	if (route->count >= MAX_WAYPOINTS) {
		return -ENOBUFS;
	}

	struct waypoint *slot = &route->points[route->count];

	memset(slot, 0, sizeof(*slot));
	pb_parser_init(&route->point_ctx, &wp_cfg, slot);
	return pb_parser_set_submessage(ctx, &route->point_ctx);
}

static void on_route_end(struct pb_parser_ctx *ctx, uint32_t tag,
                         enum pb_parser_wire_type wire_type, size_t bytes_decoded, void *user_data)
{
	struct route_msg *route = (struct route_msg *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 1U) {
		route->count++;
	}
}

int main(void)
{
	/*
	 * 2 repeated waypoints on field 1:
	 *   wp 0: id=1, alt_m=100 (zigzag 200 -> C8 01) -> 0A 05 08 01 10 C8 01
	 *   wp 1: id=2, alt_m=-10 (zigzag  19 -> 13)    -> 0A 04 08 02 10 13
	 */
	static const uint8_t wire[] = {
	        0x0A, 0x05, 0x08, 0x01, 0x10, 0xC8, 0x01, 0x0A, 0x04, 0x08, 0x02, 0x10, 0x13,
	};

	static const struct pb_parser_config route_cfg = {
	        .start_field = on_route_start,
	        .end_field = on_route_end,
	};

	struct route_msg route = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&ctx, &route_cfg, &route);

	int ret = pb_parser_feed_buf(&ctx, wire, sizeof(wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}

	if (ret == 0) {
		printk("Repeated static OK: count=%zu\n", route.count);
		for (size_t i = 0U; i < route.count; i++) {
			printk("  [%zu] id=%u alt_m=%d\n", i, route.points[i].id,
			       route.points[i].alt_m);
		}
	} else {
		printk("Repeated static failed: %d\n", ret);
	}

	return ret;
}
