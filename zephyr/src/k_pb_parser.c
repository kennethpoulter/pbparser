/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

#include <pbparser/k_pb_parser.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(pbparser, CONFIG_PB_PARSER_LOG_LEVEL);

int k_pb_parser_init(struct k_pb_parser_ctx *kctx, const struct pb_parser_config *cfg,
                     void *user_data)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	kctx->lock = (struct k_spinlock){};
	return pb_parser_init(&kctx->ctx, cfg, user_data);
}

int k_pb_parser_reset(struct k_pb_parser_ctx *kctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kctx->lock);
	int ret = pb_parser_reset(&kctx->ctx);

	k_spin_unlock(&kctx->lock, key);
	return ret;
}

int k_pb_parser_feed(struct k_pb_parser_ctx *kctx, uint8_t byte)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kctx->lock);
	int ret = pb_parser_feed(&kctx->ctx, byte);

	k_spin_unlock(&kctx->lock, key);
	return ret;
}

int k_pb_parser_feed_buf(struct k_pb_parser_ctx *kctx, const uint8_t *buf, size_t len)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kctx->lock);
	int ret = pb_parser_feed_buf(&kctx->ctx, buf, len);

	k_spin_unlock(&kctx->lock, key);
	return ret;
}

int k_pb_parser_finish(struct k_pb_parser_ctx *kctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kctx->lock);
	int ret = pb_parser_finish(&kctx->ctx);

	k_spin_unlock(&kctx->lock, key);
	return ret;
}

int k_pb_parser_last_error(struct k_pb_parser_ctx *kctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kctx->lock);
	int ret = pb_parser_last_error(&kctx->ctx);

	k_spin_unlock(&kctx->lock, key);
	return ret;
}

int k_pb_parser_delimited_init(struct k_pb_parser_delimited_ctx *kdctx,
                               const struct pb_parser_config *cfg, void *user_data)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	kdctx->lock = (struct k_spinlock){};
	return pb_parser_delimited_init(&kdctx->dctx, cfg, user_data);
}

int k_pb_parser_delimited_reset(struct k_pb_parser_delimited_ctx *kdctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kdctx->lock);
	int ret = pb_parser_delimited_reset(&kdctx->dctx);

	k_spin_unlock(&kdctx->lock, key);
	return ret;
}

int k_pb_parser_delimited_feed(struct k_pb_parser_delimited_ctx *kdctx, uint8_t byte)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kdctx->lock);
	int ret = pb_parser_delimited_feed(&kdctx->dctx, byte);

	k_spin_unlock(&kdctx->lock, key);
	return ret;
}

int k_pb_parser_delimited_feed_buf(struct k_pb_parser_delimited_ctx *kdctx, const uint8_t *buf,
                                   size_t len)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kdctx->lock);
	int ret = pb_parser_delimited_feed_buf(&kdctx->dctx, buf, len);

	k_spin_unlock(&kdctx->lock, key);
	return ret;
}

int k_pb_parser_delimited_finish(struct k_pb_parser_delimited_ctx *kdctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kdctx->lock);
	int ret = pb_parser_delimited_finish(&kdctx->dctx);

	k_spin_unlock(&kdctx->lock, key);
	return ret;
}

int k_pb_parser_delimited_last_error(struct k_pb_parser_delimited_ctx *kdctx)
{
#if PB_PARSER_RUNTIME_CHECKS
	if (kdctx == NULL) {
		return -EINVAL;
	}
#endif

	k_spinlock_key_t key = k_spin_lock(&kdctx->lock);
	int ret = pb_parser_delimited_last_error(&kdctx->dctx);

	k_spin_unlock(&kdctx->lock, key);
	return ret;
}
