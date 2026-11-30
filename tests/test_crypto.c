/*
 * RetroTalk - crypto 단위 테스트
 */
#include "crypto.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void test_sha256(void)
{
    char hex[RT_SHA256_HEX];
    assert(rt_sha256("abc", 3, hex) == 0);
    assert(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223"
                       "b00361a396177a9cb410ff61f20015ad") == 0);

    assert(rt_sha256("", 0, hex) == 0);
    assert(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb924"
                       "27ae41e4649b934ca495991b7852b855") == 0);
}

static void test_password(void)
{
    char salt[RT_SALT_HEX];
    char hash[RT_SHA256_HEX];
    assert(rt_password_create("password123", salt, hash) == 0);
    assert(strlen(salt) == 32);
    assert(strlen(hash) == 64);
    assert(rt_password_verify("password123", salt, hash) == 1);
    assert(rt_password_verify("wrong", salt, hash) == 0);
}

static void test_hex(void)
{
    uint8_t data[4] = {0x00, 0x1f, 0xab, 0xff};
    char hex[16];
    assert(rt_hex_encode(data, sizeof(data), hex, sizeof(hex)) == 0);
    assert(strcmp(hex, "001fabff") == 0);

    uint8_t out[4];
    assert(rt_hex_decode(hex, out, sizeof(out)) == 4);
    assert(memcmp(data, out, 4) == 0);
}

static void test_file_sha(void)
{
    char path[] = "/tmp/retrotalk_sha_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    assert(write(fd, "abc", 3) == 3);
    close(fd);

    char hex[RT_SHA256_HEX];
    assert(rt_sha256_file(path, hex) == 0);
    assert(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223"
                       "b00361a396177a9cb410ff61f20015ad") == 0);
    unlink(path);
}

int main(void)
{
    test_sha256();
    test_password();
    test_hex();
    test_file_sha();
    printf("test_crypto: PASS\n");
    return 0;
}
