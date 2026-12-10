/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Copyright (c) 2026 Kenneth Poulter
 */

/**
 * @file
 * @brief Zephyr RTOS ISR-safe wrapper API for pbparser (k_pb_parser_*).
 *
 * Wraps @c struct pb_parser_ctx and @c struct pb_parser_delimited_ctx with a
 * @c struct k_spinlock so bytes can be fed safely from UART ISRs while threads
 * reset or inspect parser state.
 */

#ifndef PBPARSER_K_PB_PARSER_H_
#define PBPARSER_K_PB_PARSER_H_

#include <pbparser/pb_parser.h>
#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Zephyr ISR-safe externally framed Protobuf parser context.
 */
struct k_pb_parser_ctx {
	/** Underlying pure-C parser context. */
	struct pb_parser_ctx ctx;
	/** Spinlock protecting concurrent ISR and thread access. */
	struct k_spinlock lock;
};

/**
 * @brief Zephyr ISR-safe length-delimited Protobuf parser context.
 */
struct k_pb_parser_delimited_ctx {
	/** Underlying pure-C delimited parser context. */
	struct pb_parser_delimited_ctx dctx;
	/** Spinlock protecting concurrent ISR and thread access. */
	struct k_spinlock lock;
};

/* --------------------------------------------------------------------------
 * Externally framed Zephyr API
 * -------------------------------------------------------------------------- */

/**
 * @brief Initialize a Zephyr parser context for externally framed messages.
 *
 * @param kctx Zephyr parser context.
 * @param cfg  Parser callback configuration.
 * @return 0 on success, negative errno on error.
 */
int k_pb_parser_init(struct k_pb_parser_ctx *kctx, const struct pb_parser_config *cfg,
                     void *user_data);

/**
 * @brief Reset parser state under spinlock protection.
 *
 * @param kctx Zephyr parser context.
 * @return 0 on success, negative errno on error.
 */
int k_pb_parser_reset(struct k_pb_parser_ctx *kctx);

/**
 * @brief Feed a single byte into an externally framed parser (ISR-safe).
 *
 * @param kctx Zephyr parser context initialized with @c k_pb_parser_init().
 * @param byte Next input byte.
 * @return 0 on success, or negative errno on error.
 */
int k_pb_parser_feed(struct k_pb_parser_ctx *kctx, uint8_t byte);

/**
 * @brief Feed a buffer of bytes into an externally framed parser.
 *
 * @param kctx Zephyr parser context initialized with @c k_pb_parser_init().
 * @param buf  Input buffer.
 * @param len  Number of bytes to feed.
 * @return 0 on success, or negative errno on error.
 */
int k_pb_parser_feed_buf(struct k_pb_parser_ctx *kctx, const uint8_t *buf, size_t len);

/**
 * @brief Verify clean field boundary under spinlock protection.
 *
 * @param kctx Zephyr parser context.
 * @return 0 if at clean boundary, negative errno otherwise.
 */
int k_pb_parser_finish(struct k_pb_parser_ctx *kctx);

/**
 * @brief Read last sticky error code under spinlock protection.
 *
 * @param kctx Zephyr parser context.
 * @return 0 or negative errno value.
 */
int k_pb_parser_last_error(struct k_pb_parser_ctx *kctx);

/* --------------------------------------------------------------------------
 * Length-delimited Zephyr API
 * -------------------------------------------------------------------------- */

/**
 * @brief Initialize a Zephyr parser context for length-delimited frames.
 *
 * @param kdctx Zephyr delimited parser context.
 * @param cfg   Delimited parser callback configuration.
 * @return 0 on success, negative errno on error.
 */
int k_pb_parser_delimited_init(struct k_pb_parser_delimited_ctx *kdctx,
                               const struct pb_parser_config *cfg, void *user_data);

/**
 * @brief Reset delimited parser state under spinlock protection.
 *
 * @param kdctx Zephyr delimited parser context.
 * @return 0 on success, negative errno on error.
 */
int k_pb_parser_delimited_reset(struct k_pb_parser_delimited_ctx *kdctx);

/**
 * @brief Feed a single byte into a length-delimited parser (ISR-safe).
 *
 * @param kdctx Zephyr delimited parser context.
 * @param byte  Next input byte.
 * @return 0 on success, PB_PARSER_FRAME_DONE (1) when a delimited frame
 *         completes, or negative errno on error.
 */
int k_pb_parser_delimited_feed(struct k_pb_parser_delimited_ctx *kdctx, uint8_t byte);

/**
 * @brief Feed a buffer of bytes into a length-delimited parser.
 *
 * @param kdctx Zephyr delimited parser context.
 * @param buf   Input buffer.
 * @param len   Number of bytes to feed.
 * @return 0 on success, PB_PARSER_FRAME_DONE (1) on delimited frame completion,
 *         or negative errno on error.
 */
int k_pb_parser_delimited_feed_buf(struct k_pb_parser_delimited_ctx *kdctx, const uint8_t *buf,
                                   size_t len);

/**
 * @brief Verify delimited parser is cleanly between frames under spinlock.
 *
 * @param kdctx Zephyr delimited parser context.
 * @return 0 if cleanly between frames, negative errno otherwise.
 */
int k_pb_parser_delimited_finish(struct k_pb_parser_delimited_ctx *kdctx);

/**
 * @brief Read last sticky error code from a delimited parser under spinlock.
 *
 * @param kdctx Zephyr delimited parser context.
 * @return 0 or negative errno value.
 */
int k_pb_parser_delimited_last_error(struct k_pb_parser_delimited_ctx *kdctx);

#ifdef __cplusplus
}
#endif

#endif /* PBPARSER_K_PB_PARSER_H_ */
