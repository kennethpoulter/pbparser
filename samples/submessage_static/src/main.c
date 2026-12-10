/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 *
 * Sample: Static stack-allocated submessage decoding (zero heap usage).
 */

#include <pbparser/pb_parser.h>
#include <zephyr/sys/printk.h>

struct gps_fix {
	int32_t lat_e7;
	int32_t lon_e7;
	uint32_t sats;
};

struct tracker_packet {
	uint32_t seq;
	struct gps_fix fix;
	struct pb_parser_ctx fix_ctx;
	bool has_fix;
};

static int on_fix_start(struct pb_parser_ctx *ctx, uint32_t tag, enum pb_parser_wire_type wire_type,
                        void *user_data)
{
	struct gps_fix *fix = (struct gps_fix *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_svarint(ctx, &fix->lat_e7, sizeof(fix->lat_e7));
	case 2:
		return pb_parser_set_svarint(ctx, &fix->lon_e7, sizeof(fix->lon_e7));
	case 3:
		return pb_parser_set_varint(ctx, &fix->sats, sizeof(fix->sats));
	default:
		return pb_parser_skip(ctx);
	}
}

static int on_packet_start(struct pb_parser_ctx *ctx, uint32_t tag,
                           enum pb_parser_wire_type wire_type, void *user_data)
{
	struct tracker_packet *pkt = (struct tracker_packet *)user_data;
	(void)wire_type;

	switch (tag) {
	case 1:
		return pb_parser_set_varint(ctx, &pkt->seq, sizeof(pkt->seq));
	case 2:
		return pb_parser_set_submessage(ctx, &pkt->fix_ctx);
	default:
		return pb_parser_skip(ctx);
	}
}

static void on_packet_end(struct pb_parser_ctx *ctx, uint32_t tag,
                          enum pb_parser_wire_type wire_type, size_t bytes_decoded, void *user_data)
{
	struct tracker_packet *pkt = (struct tracker_packet *)user_data;
	(void)ctx;
	(void)wire_type;
	(void)bytes_decoded;

	if (tag == 2U) {
		pkt->has_fix = true;
	}
}

int main(void)
{
	/*
	 * tracker_packet:
	 *   field 1 (varint): seq = 12                     -> 08 0C
	 *   field 2 (submessage, len=8):
	 *     fix.lat_e7 = -100 (zigzag 199 -> C7 01)      -> 08 C7 01
	 *     fix.lon_e7 =  200 (zigzag 400 -> 90 03)      -> 10 90 03
	 *     fix.sats   =    8                            -> 18 08
	 */
	static const uint8_t wire[] = {
	        0x08, 0x0C, 0x12, 0x08, 0x08, 0xC7, 0x01, 0x10, 0x90, 0x03, 0x18, 0x08,
	};

	static const struct pb_parser_config fix_cfg = {
	        .start_field = on_fix_start,
	};
	static const struct pb_parser_config pkt_cfg = {
	        .start_field = on_packet_start,
	        .end_field = on_packet_end,
	};

	struct tracker_packet pkt = {0};
	struct pb_parser_ctx ctx;

	pb_parser_init(&pkt.fix_ctx, &fix_cfg, &pkt.fix);
	pb_parser_init(&ctx, &pkt_cfg, &pkt);

	int ret = pb_parser_feed_buf(&ctx, wire, sizeof(wire));

	if (ret == 0) {
		ret = pb_parser_finish(&ctx);
	}

	if (ret == 0) {
		printk("Static submessage OK: seq=%u has_fix=%d lat=%d lon=%d sats=%u\n", pkt.seq,
		       pkt.has_fix, pkt.fix.lat_e7, pkt.fix.lon_e7, pkt.fix.sats);
	} else {
		printk("Decode failed: %d\n", ret);
	}

	return ret;
}
