/*
 * RetroTalk - crypto.h
 * SHA-256, PBKDF2-HMAC-SHA256, 안전한 난수, 상수 시간 비교.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_CRYPTO_H
#define RT_CRYPTO_H

#include "common.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *ctx;
} rt_sha256_ctx_t;

int  rt_random_bytes(void *buf, size_t len);
int  rt_hex_encode(const uint8_t *in, size_t in_len, char *out, size_t out_size);
int  rt_hex_decode(const char *in, uint8_t *out, size_t out_size);

int  rt_sha256(const void *data, size_t len, char out_hex[RT_SHA256_HEX]);
int  rt_sha256_file(const char *path, char out_hex[RT_SHA256_HEX]);
int  rt_sha256_start(rt_sha256_ctx_t *ctx);
int  rt_sha256_update(rt_sha256_ctx_t *ctx, const void *data, size_t len);
int  rt_sha256_finish(rt_sha256_ctx_t *ctx, char out_hex[RT_SHA256_HEX]);
void rt_sha256_abort(rt_sha256_ctx_t *ctx);

int  rt_password_create(const char *password,
                        char salt_hex[RT_SALT_HEX],
                        char hash_hex[RT_SHA256_HEX]);
int  rt_password_hash(const char *password, const char *salt_hex,
                      char hash_hex[RT_SHA256_HEX]);
int  rt_password_verify(const char *password, const char *salt_hex,
                        const char *hash_hex);

int  rt_constant_time_eq(const void *a, const void *b, size_t len);

#endif /* RT_CRYPTO_H */
