/*
 * RetroTalk - protocol 단위 테스트
 */
#include "protocol.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void test_buffer(void)
{
    rt_pb_t b;
    rt_pb_init(&b);
    assert(rt_pb_add_str(&b, "hello") == 0);
    assert(rt_pb_add_str(&b, "world") == 0);
    assert(b.len == 12);
    assert(memcmp(b.data, "hello\0world\0", 12) == 0);
    rt_pb_free(&b);
}

static void test_fields_roundtrip(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    const char *fields[] = {"123", "retro", "안녕하세요", ""};
    assert(rt_send_fields(sv[0], 0x42, fields, 4) == 0);

    uint8_t type = 0;
    uint8_t *payload = NULL;
    uint32_t len = 0;
    assert(rt_recv_frame(sv[1], &type, &payload, &len) == RT_RECV_OK);
    assert(type == 0x42);

    rt_fields_t f;
    assert(rt_fields_parse(payload, len, &f) == 0);
    assert(f.count == 4);
    assert(strcmp(rt_fields_get(&f, 0), "123") == 0);
    assert(strcmp(rt_fields_get(&f, 1), "retro") == 0);
    assert(strcmp(rt_fields_get(&f, 2), "안녕하세요") == 0);
    assert(strcmp(rt_fields_get(&f, 3), "") == 0);
    assert(rt_fields_get_int(&f, 0, -1) == 123);
    rt_fields_free(&f);

    close(sv[0]);
    close(sv[1]);
}

static void test_many_fields(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    char storage[600][16];
    const char *fields[600];
    for (int i = 0; i < 600; ++i) {
        snprintf(storage[i], sizeof(storage[i]), "f%d", i);
        fields[i] = storage[i];
    }
    assert(rt_send_fields(sv[0], 0x45, fields, 600) == 0);
    uint8_t type;
    uint8_t *payload;
    uint32_t len;
    assert(rt_recv_frame(sv[1], &type, &payload, &len) == RT_RECV_OK);
    rt_fields_t f;
    assert(rt_fields_parse(payload, len, &f) == 0);
    assert(f.count == 600);
    assert(strcmp(rt_fields_get(&f, 0), "f0") == 0);
    assert(strcmp(rt_fields_get(&f, 599), "f599") == 0);
    rt_fields_free(&f);
    close(sv[0]);
    close(sv[1]);
}

static void test_file_chunk(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    const char data[] = "abcdef";
    assert(rt_send_file_chunk(sv[0], 0x50, 7, 123456789ULL,
                              data, sizeof(data) - 1) == 0);
    uint8_t type;
    uint8_t *payload;
    uint32_t len;
    assert(rt_recv_frame(sv[1], &type, &payload, &len) == RT_RECV_OK);
    assert(type == 0x50);

    uint32_t tid = 0;
    uint64_t offset = 0;
    const uint8_t *out = NULL;
    uint32_t out_len = 0;
    assert(rt_parse_file_chunk(payload, len, &tid, &offset,
                               &out, &out_len) == 0);
    assert(tid == 7);
    assert(offset == 123456789ULL);
    assert(out_len == 6);
    assert(memcmp(out, data, 6) == 0);
    rt_free_frame(payload);
    close(sv[0]);
    close(sv[1]);
}

int main(void)
{
    test_buffer();
    test_fields_roundtrip();
    test_many_fields();
    test_file_chunk();
    printf("test_protocol: PASS\n");
    return 0;
}
