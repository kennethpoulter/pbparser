/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/pb_parser.h>

#include <limits.h>
#include <string.h>

/* Packed per-field flags stored in ctx->field_flags */
#define PB_PARSER_FLAG_CONFIGURED (1U << 0U)
#define PB_PARSER_FLAG_SVARINT (1U << 1U)
#define PB_PARSER_FLAG_STRING (1U << 2U)
#define PB_PARSER_FLAG_SUBMESSAGE (1U << 3U)
#define PB_PARSER_FLAG_SKIP (1U << 4U)

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define PB_PARSER_BIG_ENDIAN 1
#else
#define PB_PARSER_BIG_ENDIAN 0
#endif

/* Forward declarations of state machine functions */
static int parse_wt_tag(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_tag(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_varint(struct pb_parser_ctx *ctx, uint8_t byte);
#if PB_PARSER_BIG_ENDIAN
static int parse_fixed_be(struct pb_parser_ctx *ctx, uint8_t byte);
#endif
static int parse_len(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_bytes(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_submessage(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_skip_varint(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_skip_bytes(struct pb_parser_ctx *ctx, uint8_t byte);
static int parse_error(struct pb_parser_ctx *ctx, uint8_t byte);

static int set_error(struct pb_parser_ctx *ctx, int err)
{
	ctx->meta.last_err = err;
	ctx->state_fn = parse_error;
	return err;
}

static inline bool is_valid_wire_type(uint8_t wt)
{
	/* Valid wire types: 0 (VARINT), 1 (64BIT), 2 (STRING), 5 (32BIT) -> mask 0x27 */
	return (((1U << wt) & 0x27U) != 0U);
}

#if PB_PARSER_RUNTIME_CHECKS
static inline bool is_valid_int_size(size_t max_size)
{
#ifdef PB_PARSER_NO_64BIT
	return (max_size == 1U) || (max_size == 2U) || (max_size == 4U);
#else
	return (max_size == 1U) || (max_size == 2U) || (max_size == 4U) || (max_size == 8U);
#endif
}
#endif

static inline void notify_end_field(struct pb_parser_ctx *ctx, size_t bytes_decoded)
{
	if (ctx->cfg.end_field != NULL) {
		ctx->cfg.end_field(ctx, ctx->meta.tag, (enum pb_parser_wire_type)ctx->wire_type,
		                   bytes_decoded, ctx->user_data);
	}
}

static int parse_error(struct pb_parser_ctx *ctx, uint8_t byte)
{
	(void)byte;
	return ctx->meta.last_err;
}

static int store_varint(struct pb_parser_ctx *ctx, pb_parser_uint_t raw)
{
	bool is_signed = (ctx->field_flags & PB_PARSER_FLAG_SVARINT) != 0U;
	pb_parser_uint_t val =
	        is_signed ? ((raw >> 1U) ^ ((pb_parser_uint_t)0U - (raw & 1U))) : raw;

	if (ctx->size.max_size < sizeof(pb_parser_uint_t)) {
		uint8_t bits = (uint8_t)(ctx->size.max_size * 8U);
		uint8_t sign_bit = (uint8_t)(bits - 1U);
		pb_parser_uint_t sign_ones = ~(pb_parser_uint_t)0U >> sign_bit;
		bool fits_neg = ((val >> sign_bit) == sign_ones);
		bool fits_pos = is_signed ? ((val >> sign_bit) == 0U) : ((val >> bits) == 0U);

		if (!fits_pos && !fits_neg) {
			return -EOVERFLOW;
		}
	}

	if (ctx->size.max_size == 1U) {
		uint8_t v = (uint8_t)val;

		memcpy(ctx->target.dst, &v, sizeof(v));
	} else if (ctx->size.max_size == 2U) {
		uint16_t v = (uint16_t)val;

		memcpy(ctx->target.dst, &v, sizeof(v));
	} else if (ctx->size.max_size == 4U) {
		uint32_t v = (uint32_t)val;

		memcpy(ctx->target.dst, &v, sizeof(v));
	} else {
#ifndef PB_PARSER_NO_64BIT
		uint64_t v = (uint64_t)val;

		memcpy(ctx->target.dst, &v, sizeof(v));
#else
		return -EOVERFLOW;
#endif
	}

	return 0;
}

static inline int accumulate_varint_byte(pb_parser_uint_t *acc, uint8_t *shift, uint8_t byte,
                                         bool *done)
{
	uint8_t payload = byte & 0x7FU;
	bool cont = (byte & 0x80U) != 0U;

#ifdef PB_PARSER_NO_64BIT
	if ((*shift == 28U) && ((payload > 0x0FU) || cont)) {
		return -EOVERFLOW;
	}
#else
	if ((*shift == 63U) && ((payload > 0x01U) || cont)) {
		return -EOVERFLOW;
	}
#endif

	*acc |= ((pb_parser_uint_t)payload) << (*shift);
	*shift += 7U;
	*done = !cont;
	return 0;
}

static int dispatch_start_field(struct pb_parser_ctx *ctx)
{
	ctx->field_flags = 0U;

	if (ctx->cfg.start_field != NULL) {
		int ret = ctx->cfg.start_field(ctx, ctx->meta.tag,
		                               (enum pb_parser_wire_type)ctx->wire_type,
		                               ctx->user_data);

		if (ret < 0) {
			return set_error(ctx, ret);
		}
	}

	if ((ctx->field_flags & PB_PARSER_FLAG_CONFIGURED) == 0U) {
		return pb_parser_skip(ctx);
	}

	return 0;
}

static int parse_wt_tag(struct pb_parser_ctx *ctx, uint8_t byte)
{
	uint8_t wt = byte & 0x07U;

	if (!is_valid_wire_type(wt)) {
		return set_error(ctx, -EBADMSG);
	}

	ctx->wire_type = wt;
	ctx->meta.tag = (uint32_t)((byte >> 3U) & 0x0FU);

	if ((byte & 0x80U) != 0U) {
		ctx->shift = 4U;
		ctx->state_fn = parse_tag;
		return 0;
	}

	if (ctx->meta.tag == 0U) {
		return set_error(ctx, -EBADMSG);
	}

	return dispatch_start_field(ctx);
}

static int parse_tag(struct pb_parser_ctx *ctx, uint8_t byte)
{
	uint8_t payload = byte & 0x7FU;
	bool cont = (byte & 0x80U) != 0U;

	/* Protobuf field numbers are 29-bit unsigned integers (1 .. 536870911). */
	if ((ctx->shift == 25U) && ((payload > 0x0FU) || cont)) {
		return set_error(ctx, -EOVERFLOW);
	}

	ctx->meta.tag |= ((uint32_t)payload) << ctx->shift;
	ctx->shift += 7U;

	if (cont) {
		return 0;
	}

	if (ctx->meta.tag == 0U) {
		return set_error(ctx, -EBADMSG);
	}

	return dispatch_start_field(ctx);
}

static int parse_varint(struct pb_parser_ctx *ctx, uint8_t byte)
{
	bool done = false;
	int ret = accumulate_varint_byte(&ctx->acc.varint_acc, &ctx->shift, byte, &done);

	if (ret < 0) {
		return set_error(ctx, ret);
	}

	ctx->byte_count++;

	if (!done) {
		return 0;
	}

	ret = store_varint(ctx, ctx->acc.varint_acc);
	if (ret < 0) {
		return set_error(ctx, ret);
	}

	ctx->state_fn = parse_wt_tag;
	notify_end_field(ctx, ctx->byte_count);
	return 0;
}

#if PB_PARSER_BIG_ENDIAN
static int parse_fixed_be(struct pb_parser_ctx *ctx, uint8_t byte)
{
	uint8_t *out = (uint8_t *)ctx->target.dst;

	ctx->size.len_remaining--;
	out[ctx->size.len_remaining] = byte;

	if (ctx->size.len_remaining > 0U) {
		return 0;
	}

	ctx->state_fn = parse_wt_tag;
	notify_end_field(ctx, ctx->acc.bytes_decoded);
	return 0;
}
#endif

static int parse_len(struct pb_parser_ctx *ctx, uint8_t byte)
{
	bool done = false;
	int ret = accumulate_varint_byte(&ctx->acc.varint_acc, &ctx->shift, byte, &done);

	if (ret < 0) {
		return set_error(ctx, ret);
	}

	if (!done) {
		return 0;
	}

	if (ctx->acc.varint_acc > (pb_parser_uint_t)SIZE_MAX) {
		return set_error(ctx, -EOVERFLOW);
	}

	size_t len = (size_t)ctx->acc.varint_acc;

	if ((ctx->field_flags & PB_PARSER_FLAG_SKIP) != 0U) {
		ctx->size.len_remaining = len;
		ctx->state_fn = (len == 0U) ? parse_wt_tag : parse_skip_bytes;
		return 0;
	}

	if ((ctx->field_flags & PB_PARSER_FLAG_SUBMESSAGE) != 0U) {
		ctx->target.sub_ctx->state_fn = parse_wt_tag;
		ctx->acc.bytes_decoded = len;
		ctx->size.len_remaining = len;
		if (len == 0U) {
			ctx->state_fn = parse_wt_tag;
			notify_end_field(ctx, 0U);
			return 0;
		}
		ctx->state_fn = parse_submessage;
		return 0;
	}

	bool is_str = (ctx->field_flags & PB_PARSER_FLAG_STRING) != 0U;
	size_t limit = is_str ? (ctx->size.max_size - 1U) : ctx->size.max_size;

	if (len > limit) {
		return set_error(ctx, -ENOBUFS);
	}

	ctx->acc.bytes_decoded = len;
	ctx->size.len_remaining = len;

	if (len == 0U) {
		if (is_str) {
			((char *)ctx->target.dst)[0] = '\0';
		}
		ctx->state_fn = parse_wt_tag;
		notify_end_field(ctx, 0U);
		return 0;
	}

	ctx->state_fn = parse_bytes;
	return 0;
}

static int parse_bytes(struct pb_parser_ctx *ctx, uint8_t byte)
{
	uint8_t *out = (uint8_t *)ctx->target.dst;

	*out++ = byte;
	ctx->target.dst = out;
	ctx->size.len_remaining--;

	if (ctx->size.len_remaining > 0U) {
		return 0;
	}

	if ((ctx->field_flags & PB_PARSER_FLAG_STRING) != 0U) {
		*out = '\0';
	}

	ctx->state_fn = parse_wt_tag;
	notify_end_field(ctx, ctx->acc.bytes_decoded);
	return 0;
}

static int parse_submessage(struct pb_parser_ctx *ctx, uint8_t byte)
{
	int ret = ctx->target.sub_ctx->state_fn(ctx->target.sub_ctx, byte);

	if (ret < 0) {
		return set_error(ctx, ret);
	}

	ctx->size.len_remaining--;

	if (ctx->size.len_remaining > 0U) {
		return 0;
	}

	ret = pb_parser_finish(ctx->target.sub_ctx);
	if (ret < 0) {
		return set_error(ctx, ret);
	}

	ctx->state_fn = parse_wt_tag;
	notify_end_field(ctx, ctx->acc.bytes_decoded);
	return 0;
}

static int parse_skip_varint(struct pb_parser_ctx *ctx, uint8_t byte)
{
	bool cont = (byte & 0x80U) != 0U;

#ifdef PB_PARSER_NO_64BIT
	if ((ctx->shift == 28U) && (((byte & 0x7FU) > 0x0FU) || cont)) {
		return set_error(ctx, -EOVERFLOW);
	}
#else
	if ((ctx->shift == 63U) && (((byte & 0x7FU) > 0x01U) || cont)) {
		return set_error(ctx, -EOVERFLOW);
	}
#endif

	ctx->shift += 7U;
	if (!cont) {
		ctx->state_fn = parse_wt_tag;
	}

	return 0;
}

static int parse_skip_bytes(struct pb_parser_ctx *ctx, uint8_t byte)
{
	(void)byte;
	ctx->size.len_remaining--;

	if (ctx->size.len_remaining == 0U) {
		ctx->state_fn = parse_wt_tag;
	}

	return 0;
}

/* --------------------------------------------------------------------------
 * Externally framed parser lifecycle API
 * -------------------------------------------------------------------------- */

int pb_parser_init(struct pb_parser_ctx *ctx, const struct pb_parser_config *cfg, void *user_data)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((ctx == NULL) || (cfg == NULL)) {
		return -EINVAL;
	}
#endif

	ctx->cfg = *cfg;
	ctx->user_data = user_data;
	ctx->state_fn = parse_wt_tag;
	return 0;
}

int pb_parser_reset(struct pb_parser_ctx *ctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (ctx == NULL) {
		return -EINVAL;
	}
#endif

	ctx->state_fn = parse_wt_tag;
	return 0;
}

int pb_parser_feed(struct pb_parser_ctx *ctx, uint8_t byte)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((ctx == NULL) || (ctx->state_fn == NULL)) {
		return -EINVAL;
	}
#endif

	return ctx->state_fn(ctx, byte);
}

int pb_parser_feed_buf(struct pb_parser_ctx *ctx, const uint8_t *buf, size_t len)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((ctx == NULL) || (ctx->state_fn == NULL) || ((buf == NULL) && (len > 0U))) {
		return -EINVAL;
	}
#endif

	for (size_t i = 0U; i < len; i++) {
		int ret = ctx->state_fn(ctx, buf[i]);

		if (ret != 0) {
			return ret;
		}
	}

	return 0;
}

int pb_parser_finish(struct pb_parser_ctx *ctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (ctx == NULL) {
		return -EINVAL;
	}
#endif

	if (ctx->state_fn == parse_error) {
		return ctx->meta.last_err;
	}

	if (ctx->state_fn != parse_wt_tag) {
		return set_error(ctx, -EBADMSG);
	}

	return 0;
}

int pb_parser_last_error(const struct pb_parser_ctx *ctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (ctx == NULL) {
		return -EINVAL;
	}
#endif

	return (ctx->state_fn == parse_error) ? ctx->meta.last_err : 0;
}

/* --------------------------------------------------------------------------
 * Length-delimited frame parser API
 * -------------------------------------------------------------------------- */

static inline int feed_delimited_unchecked(struct pb_parser_delimited_ctx *dctx, uint8_t byte)
{
	if (dctx->frame_remaining > 0U) {
		dctx->frame_remaining--;

		int ret = dctx->ctx.state_fn(&dctx->ctx, byte);

		if (ret < 0) {
			dctx->frame_remaining = 0U;
			return ret;
		}

		if (dctx->frame_remaining == 0U) {
			ret = pb_parser_finish(&dctx->ctx);
			if (ret < 0) {
				return ret;
			}
			dctx->ctx.acc.varint_acc = 0U;
			dctx->ctx.shift = 0U;
			return PB_PARSER_FRAME_DONE;
		}

		return 0;
	}

	if (dctx->ctx.state_fn == parse_error) {
		return dctx->ctx.meta.last_err;
	}

	bool done = false;
	int ret = accumulate_varint_byte(&dctx->ctx.acc.varint_acc, &dctx->ctx.shift, byte, &done);

	if (ret < 0) {
		return set_error(&dctx->ctx, ret);
	}

	if (!done) {
		return 0;
	}

	if (dctx->ctx.acc.varint_acc > (pb_parser_uint_t)SIZE_MAX) {
		return set_error(&dctx->ctx, -EOVERFLOW);
	}

	size_t frame_len = (size_t)dctx->ctx.acc.varint_acc;

	dctx->ctx.acc.varint_acc = 0U;
	dctx->ctx.shift = 0U;

	if (frame_len == 0U) {
		return PB_PARSER_FRAME_DONE;
	}

	dctx->ctx.state_fn = parse_wt_tag;
	dctx->frame_remaining = frame_len;
	return 0;
}

int pb_parser_delimited_init(struct pb_parser_delimited_ctx *dctx,
                             const struct pb_parser_config *cfg, void *user_data)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((dctx == NULL) || (cfg == NULL)) {
		return -EINVAL;
	}
#endif

	dctx->ctx.cfg = *cfg;
	dctx->ctx.user_data = user_data;
	return pb_parser_delimited_reset(dctx);
}

int pb_parser_delimited_reset(struct pb_parser_delimited_ctx *dctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (dctx == NULL) {
		return -EINVAL;
	}
#endif

	dctx->frame_remaining = 0U;
	dctx->ctx.acc.varint_acc = 0U;
	dctx->ctx.shift = 0U;
	dctx->ctx.state_fn = parse_wt_tag;
	return 0;
}

int pb_parser_delimited_feed(struct pb_parser_delimited_ctx *dctx, uint8_t byte)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((dctx == NULL) || (dctx->ctx.state_fn == NULL)) {
		return -EINVAL;
	}
#endif

	return feed_delimited_unchecked(dctx, byte);
}

int pb_parser_delimited_feed_buf(struct pb_parser_delimited_ctx *dctx, const uint8_t *buf,
                                 size_t len)
{
#if PB_PARSER_RUNTIME_CHECKS
	if ((dctx == NULL) || (dctx->ctx.state_fn == NULL) || ((buf == NULL) && (len > 0U))) {
		return -EINVAL;
	}
#endif

	for (size_t i = 0U; i < len; i++) {
		int ret = feed_delimited_unchecked(dctx, buf[i]);

		if (ret != 0) {
			return ret;
		}
	}

	return 0;
}

int pb_parser_delimited_finish(struct pb_parser_delimited_ctx *dctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (dctx == NULL) {
		return -EINVAL;
	}
#endif

	if (dctx->ctx.state_fn == parse_error) {
		return dctx->ctx.meta.last_err;
	}

	if ((dctx->frame_remaining > 0U) || (dctx->ctx.shift != 0U)) {
		dctx->frame_remaining = 0U;
		return set_error(&dctx->ctx, -EBADMSG);
	}

	return 0;
}

int pb_parser_delimited_last_error(const struct pb_parser_delimited_ctx *dctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (dctx == NULL) {
		return -EINVAL;
	}
#endif

	return pb_parser_last_error(&dctx->ctx);
}

/* --------------------------------------------------------------------------
 * Destination setter API (called inside start_field)
 * -------------------------------------------------------------------------- */

static int set_field_common(struct pb_parser_ctx *ctx, uint8_t expected_wt, void *dst,
                            uint8_t flags, pb_parser_state_fn_t next_fn)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (ctx == NULL) {
		return -EINVAL;
	}
#endif

	if (ctx->wire_type != expected_wt) {
		return -EINVAL;
	}

	if (dst == NULL) {
		return -ENOMEM;
	}

	ctx->target.dst = dst;
	ctx->field_flags = flags;
	ctx->state_fn = next_fn;
	return 0;
}

int pb_parser_skip(struct pb_parser_ctx *ctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (ctx == NULL) {
		return -EINVAL;
	}
#endif

	ctx->field_flags = PB_PARSER_FLAG_CONFIGURED | PB_PARSER_FLAG_SKIP;

	if (ctx->wire_type == PB_PARSER_WT_VARINT) {
		ctx->shift = 0U;
		ctx->state_fn = parse_skip_varint;
	} else if (ctx->wire_type == PB_PARSER_WT_32BIT) {
		ctx->size.len_remaining = 4U;
		ctx->state_fn = parse_skip_bytes;
	} else if (ctx->wire_type == PB_PARSER_WT_64BIT) {
		ctx->size.len_remaining = 8U;
		ctx->state_fn = parse_skip_bytes;
	} else {
		ctx->acc.varint_acc = 0U;
		ctx->shift = 0U;
		ctx->state_fn = parse_len;
	}

	return 0;
}

int pb_parser_set_varint(struct pb_parser_ctx *ctx, void *dst, size_t max_size)
{
	int ret = set_field_common(ctx, PB_PARSER_WT_VARINT, dst, PB_PARSER_FLAG_CONFIGURED,
	                           parse_varint);

	if (ret < 0) {
		return ret;
	}

#if PB_PARSER_RUNTIME_CHECKS
	if (!is_valid_int_size(max_size)) {
		return -EINVAL;
	}
#endif

	ctx->size.max_size = max_size;
	ctx->acc.varint_acc = 0U;
	ctx->shift = 0U;
	ctx->byte_count = 0U;
	return 0;
}

int pb_parser_set_svarint(struct pb_parser_ctx *ctx, void *dst, size_t max_size)
{
	int ret = pb_parser_set_varint(ctx, dst, max_size);

	if (ret == 0) {
		ctx->field_flags |= PB_PARSER_FLAG_SVARINT;
	}

	return ret;
}

int pb_parser_set_fixed32(struct pb_parser_ctx *ctx, void *dst, size_t max_size)
{
#if PB_PARSER_BIG_ENDIAN
	pb_parser_state_fn_t fn = parse_fixed_be;
#else
	pb_parser_state_fn_t fn = parse_bytes;
#endif
	int ret = set_field_common(ctx, PB_PARSER_WT_32BIT, dst, PB_PARSER_FLAG_CONFIGURED, fn);

	if (ret < 0) {
		return ret;
	}

#if PB_PARSER_RUNTIME_CHECKS
	if (max_size < 4U) {
		return -EINVAL;
	}
#else
	(void)max_size;
#endif

	ctx->size.len_remaining = 4U;
	ctx->acc.bytes_decoded = 4U;
	return 0;
}

int pb_parser_set_fixed64(struct pb_parser_ctx *ctx, void *dst, size_t max_size)
{
#if PB_PARSER_BIG_ENDIAN
	pb_parser_state_fn_t fn = parse_fixed_be;
#else
	pb_parser_state_fn_t fn = parse_bytes;
#endif
	int ret = set_field_common(ctx, PB_PARSER_WT_64BIT, dst, PB_PARSER_FLAG_CONFIGURED, fn);

	if (ret < 0) {
		return ret;
	}

#ifdef PB_PARSER_NO_64BIT
	(void)max_size;
	return -ENOTSUP;
#else
#if PB_PARSER_RUNTIME_CHECKS
	if (max_size < 8U) {
		return -EINVAL;
	}
#else
	(void)max_size;
#endif

	ctx->size.len_remaining = 8U;
	ctx->acc.bytes_decoded = 8U;
	return 0;
#endif
}

int pb_parser_set_bytes(struct pb_parser_ctx *ctx, void *dst, size_t max_size)
{
	int ret = set_field_common(ctx, PB_PARSER_WT_STRING, dst, PB_PARSER_FLAG_CONFIGURED,
	                           parse_len);

	if (ret < 0) {
		return ret;
	}

	ctx->size.max_size = max_size;
	ctx->acc.varint_acc = 0U;
	ctx->shift = 0U;
	return 0;
}

int pb_parser_set_string(struct pb_parser_ctx *ctx, char *dst, size_t max_size)
{
	int ret = set_field_common(ctx, PB_PARSER_WT_STRING, dst,
	                           PB_PARSER_FLAG_CONFIGURED | PB_PARSER_FLAG_STRING, parse_len);

	if (ret < 0) {
		return ret;
	}

#if PB_PARSER_RUNTIME_CHECKS
	if (max_size == 0U) {
		return -EINVAL;
	}
#endif

	ctx->size.max_size = max_size;
	ctx->acc.varint_acc = 0U;
	ctx->shift = 0U;
	return 0;
}

int pb_parser_set_submessage(struct pb_parser_ctx *ctx, struct pb_parser_ctx *sub_ctx)
{
	int ret =
	        set_field_common(ctx, PB_PARSER_WT_STRING, sub_ctx,
		                 PB_PARSER_FLAG_CONFIGURED | PB_PARSER_FLAG_SUBMESSAGE, parse_len);

	if (ret < 0) {
		return ret;
	}

#if PB_PARSER_RUNTIME_CHECKS
	if ((sub_ctx == ctx) || (sub_ctx->state_fn == NULL)) {
		return -EINVAL;
	}
#endif

	ctx->acc.varint_acc = 0U;
	ctx->shift = 0U;
	return 0;
}
