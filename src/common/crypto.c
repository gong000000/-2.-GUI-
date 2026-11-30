/*
 * RetroTalk - crypto.c
 * OpenSSL EVP 기반 SHA-256 / PBKDF2-HMAC-SHA256 구현.
 */
#include "crypto.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RT_PBKDF2_ITER 120000
#define RT_SALT_BYTES  16

int rt_random_bytes(void *buf, size_t len)
{
    if (!buf && len > 0) {
        return -1;
    }
    if (len > (size_t)INT_MAX) {
        return -1;
    }
    return RAND_bytes(buf, (int)len) == 1 ? 0 : -1;
}

int rt_hex_encode(const uint8_t *in, size_t in_len, char *out, size_t out_size)
{
    static const char hex[] = "0123456789abcdef";
    if (!in || !out || out_size < in_len * 2 + 1) {
        return -1;
    }
    for (size_t i = 0; i < in_len; ++i) {
        out[i * 2]     = hex[(in[i] >> 4) & 0x0F];
        out[i * 2 + 1] = hex[in[i] & 0x0F];
    }
    out[in_len * 2] = '\0';
    return 0;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int rt_hex_decode(const char *in, uint8_t *out, size_t out_size)
{
    if (!in || !out) {
        return -1;
    }
    size_t len = strlen(in);
    if ((len & 1u) != 0 || len / 2 > out_size) {
        return -1;
    }
    for (size_t i = 0; i < len / 2; ++i) {
        int hi = hex_value(in[i * 2]);
        int lo = hex_value(in[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return (int)(len / 2);
}

int rt_sha256_start(rt_sha256_ctx_t *ctx)
{
    if (!ctx) {
        return -1;
    }
    ctx->ctx = EVP_MD_CTX_new();
    if (!ctx->ctx) {
        return -1;
    }
    if (EVP_DigestInit_ex((EVP_MD_CTX *)ctx->ctx, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free((EVP_MD_CTX *)ctx->ctx);
        ctx->ctx = NULL;
        return -1;
    }
    return 0;
}

int rt_sha256_update(rt_sha256_ctx_t *ctx, const void *data, size_t len)
{
    if (!ctx || !ctx->ctx || (!data && len > 0)) {
        return -1;
    }
    if (EVP_DigestUpdate((EVP_MD_CTX *)ctx->ctx, data, len) != 1) {
        return -1;
    }
    return 0;
}

int rt_sha256_finish(rt_sha256_ctx_t *ctx, char out_hex[RT_SHA256_HEX])
{
    if (!ctx || !ctx->ctx || !out_hex) {
        return -1;
    }
    uint8_t digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    if (EVP_DigestFinal_ex((EVP_MD_CTX *)ctx->ctx, digest, &digest_len) != 1) {
        EVP_MD_CTX_free((EVP_MD_CTX *)ctx->ctx);
        ctx->ctx = NULL;
        return -1;
    }
    EVP_MD_CTX_free((EVP_MD_CTX *)ctx->ctx);
    ctx->ctx = NULL;
    if (digest_len != 32) {
        return -1;
    }
    return rt_hex_encode(digest, digest_len, out_hex, RT_SHA256_HEX);
}

void rt_sha256_abort(rt_sha256_ctx_t *ctx)
{
    if (ctx && ctx->ctx) {
        EVP_MD_CTX_free((EVP_MD_CTX *)ctx->ctx);
        ctx->ctx = NULL;
    }
}

int rt_sha256(const void *data, size_t len, char out_hex[RT_SHA256_HEX])
{
    rt_sha256_ctx_t ctx = {0};
    if (rt_sha256_start(&ctx) != 0) {
        return -1;
    }
    static const uint8_t empty = 0;
    if (rt_sha256_update(&ctx, data ? data : &empty, len) != 0) {
        rt_sha256_abort(&ctx);
        return -1;
    }
    return rt_sha256_finish(&ctx, out_hex);
}

int rt_sha256_file(const char *path, char out_hex[RT_SHA256_HEX])
{
    if (!path || !out_hex) {
        return -1;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    rt_sha256_ctx_t ctx = {0};
    if (rt_sha256_start(&ctx) != 0) {
        close(fd);
        return -1;
    }
    uint8_t buf[64 * 1024];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            rt_sha256_abort(&ctx);
            close(fd);
            return -1;
        }
        if (n == 0) {
            break;
        }
        if (rt_sha256_update(&ctx, buf, (size_t)n) != 0) {
            rt_sha256_abort(&ctx);
            close(fd);
            return -1;
        }
    }
    close(fd);
    return rt_sha256_finish(&ctx, out_hex);
}

int rt_password_hash(const char *password, const char *salt_hex,
                     char hash_hex[RT_SHA256_HEX])
{
    if (!password || !salt_hex || !hash_hex) {
        return -1;
    }
    uint8_t salt[RT_SALT_BYTES];
    int salt_len = rt_hex_decode(salt_hex, salt, sizeof(salt));
    if (salt_len != RT_SALT_BYTES) {
        return -1;
    }
    uint8_t out[32];
    if (PKCS5_PBKDF2_HMAC(password, (int)strlen(password),
                          salt, salt_len,
                          RT_PBKDF2_ITER, EVP_sha256(),
                          (int)sizeof(out), out) != 1) {
        return -1;
    }
    return rt_hex_encode(out, sizeof(out), hash_hex, RT_SHA256_HEX);
}

int rt_password_create(const char *password,
                       char salt_hex[RT_SALT_HEX],
                       char hash_hex[RT_SHA256_HEX])
{
    if (!password || !salt_hex || !hash_hex) {
        return -1;
    }
    uint8_t salt[RT_SALT_BYTES];
    if (rt_random_bytes(salt, sizeof(salt)) != 0) {
        return -1;
    }
    if (rt_hex_encode(salt, sizeof(salt), salt_hex, RT_SALT_HEX) != 0) {
        return -1;
    }
    return rt_password_hash(password, salt_hex, hash_hex);
}

int rt_password_verify(const char *password, const char *salt_hex,
                       const char *hash_hex)
{
    if (!password || !salt_hex || !hash_hex) {
        return 0;
    }
    char computed[RT_SHA256_HEX];
    if (rt_password_hash(password, salt_hex, computed) != 0) {
        return 0;
    }
    return rt_constant_time_eq(computed, hash_hex, RT_SHA256_HEX - 1);
}

int rt_constant_time_eq(const void *a, const void *b, size_t len)
{
    if (!a || !b) {
        return 0;
    }
    return CRYPTO_memcmp(a, b, len) == 0;
}
