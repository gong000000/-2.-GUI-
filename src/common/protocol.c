/*
 * RetroTalk - protocol.c
 *
 * 와이어 포맷
 *   [u8 type][u8 flags][u16 reserved][u32 length]  (8 bytes, big-endian length)
 *   [payload ...]
 *
 * 제어 payload는 NUL로 끝나는 UTF-8 필드의 연속이다.
 * 파일 청크 payload는 [u32 transfer_id][u64 offset][u32 data_len][data]이다.
 */
#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define RT_HEADER_SIZE 8
#define RT_INITIAL_CAP 128

static int pb_reserve(rt_pb_t *b, size_t extra)
{
    if (extra > RT_MAX_FRAME || b->len > RT_MAX_FRAME - extra) {
        return -1;
    }
    size_t need = b->len + extra;
    if (need <= b->cap) {
        return 0;
    }
    size_t cap = b->cap ? b->cap : RT_INITIAL_CAP;
    while (cap < need) {
        if (cap > RT_MAX_FRAME / 2) {
            cap = RT_MAX_FRAME;
            break;
        }
        cap *= 2;
    }
    uint8_t *p = realloc(b->data, cap);
    if (!p) {
        return -1;
    }
    b->data = p;
    b->cap = cap;
    return 0;
}

void rt_pb_init(rt_pb_t *b)
{
    if (b) {
        b->data = NULL;
        b->len = 0;
        b->cap = 0;
    }
}

void rt_pb_free(rt_pb_t *b)
{
    if (b) {
        free(b->data);
        b->data = NULL;
        b->len = 0;
        b->cap = 0;
    }
}

int rt_pb_add_bytes(rt_pb_t *b, const void *data, size_t len)
{
    if (!b || (!data && len > 0)) {
        return -1;
    }
    if (pb_reserve(b, len) != 0) {
        return -1;
    }
    if (len > 0) {
        memcpy(b->data + b->len, data, len);
    }
    b->len += len;
    return 0;
}

int rt_pb_add_str(rt_pb_t *b, const char *s)
{
    if (!s) {
        s = "";
    }
    size_t n = strlen(s);
    if (n + 1 > RT_MAX_FRAME) {
        return -1;
    }
    if (pb_reserve(b, n + 1) != 0) {
        return -1;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len++] = '\0';
    return 0;
}

int rt_pb_add_u32(rt_pb_t *b, uint32_t v)
{
    uint32_t n = htonl(v);
    return rt_pb_add_bytes(b, &n, sizeof(n));
}

int rt_pb_add_u64(rt_pb_t *b, uint64_t v)
{
    uint8_t buf[8];
    for (int i = 7; i >= 0; --i) {
        buf[i] = (uint8_t)(v & 0xFFu);
        v >>= 8;
    }
    return rt_pb_add_bytes(b, buf, sizeof(buf));
}

static int write_full(int fd, const void *buf, size_t len)
{
    const uint8_t *p = buf;
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, p + off, len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

int rt_send_frame(int fd, uint8_t type, const rt_pb_t *payload)
{
    if (fd < 0 || !payload || payload->len > RT_MAX_FRAME) {
        return -1;
    }

    uint8_t header[RT_HEADER_SIZE];
    uint32_t len = htonl((uint32_t)payload->len);
    header[0] = type;
    header[1] = 0;
    header[2] = 0;
    header[3] = 0;
    memcpy(header + 4, &len, sizeof(len));

    if (write_full(fd, header, sizeof(header)) != 0) {
        return -1;
    }
    if (payload->len > 0 && write_full(fd, payload->data, payload->len) != 0) {
        return -1;
    }
    return 0;
}

int rt_send_fields(int fd, uint8_t type, const char **fields, int count)
{
    rt_pb_t b;
    rt_pb_init(&b);
    for (int i = 0; i < count; ++i) {
        if (rt_pb_add_str(&b, fields[i] ? fields[i] : "") != 0) {
            rt_pb_free(&b);
            return -1;
        }
    }
    int rc = rt_send_frame(fd, type, &b);
    rt_pb_free(&b);
    return rc;
}

int rt_send_file_chunk(int fd, uint8_t type, uint32_t transfer_id,
                       uint64_t offset, const void *data, uint32_t data_len)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (rt_pb_add_u32(&b, transfer_id) != 0 ||
        rt_pb_add_u64(&b, offset) != 0 ||
        rt_pb_add_u32(&b, data_len) != 0 ||
        rt_pb_add_bytes(&b, data, data_len) != 0) {
        rt_pb_free(&b);
        return -1;
    }
    int rc = rt_send_frame(fd, type, &b);
    rt_pb_free(&b);
    return rc;
}

/*
 * 반환값:
 *   1  성공
 *   0  상대가 정상 종료
 *   2  데이터 없이 타임아웃 (SO_RCVTIMEO)
 *  -1  오류 또는 프레임 중간 종료
 */
static int read_full(int fd, void *buf, size_t len, int *got_any)
{
    uint8_t *p = buf;
    size_t off = 0;
    while (off < len) {
        ssize_t n = recv(fd, p + off, len - off, 0);
        if (n == 0) {
            return 0;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (off == 0 && (!got_any || !*got_any)) {
                    return 2;
                }
                return -1;
            }
            return -1;
        }
        off += (size_t)n;
        if (got_any) {
            *got_any = 1;
        }
    }
    return 1;
}

int rt_recv_frame(int fd, uint8_t *type, uint8_t **payload, uint32_t *len)
{
    if (fd < 0 || !type || !payload || !len) {
        return RT_RECV_ERROR;
    }
    *payload = NULL;
    *len = 0;

    uint8_t header[RT_HEADER_SIZE];
    int got_any = 0;
    int rc = read_full(fd, header, sizeof(header), &got_any);
    if (rc == 0) {
        return RT_RECV_CLOSED;
    }
    if (rc == 2) {
        return RT_RECV_TIMEOUT;
    }
    if (rc < 0) {
        return RT_RECV_ERROR;
    }

    uint32_t nlen = 0;
    memcpy(&nlen, header + 4, sizeof(nlen));
    nlen = ntohl(nlen);
    if (nlen > RT_MAX_FRAME) {
        return RT_RECV_ERROR;
    }

    uint8_t *buf = malloc((size_t)nlen + 1);
    if (!buf) {
        return RT_RECV_ERROR;
    }
    if (nlen > 0) {
        rc = read_full(fd, buf, nlen, &got_any);
        if (rc != 1) {
            free(buf);
            return RT_RECV_ERROR;
        }
    }
    buf[nlen] = '\0';

    *type = header[0];
    *payload = buf;
    *len = nlen;
    return RT_RECV_OK;
}

void rt_free_frame(uint8_t *payload)
{
    free(payload);
}

int rt_fields_parse(uint8_t *payload, uint32_t len, rt_fields_t *out)
{
    if (!out) {
        return -1;
    }
    out->fields = NULL;
    out->count = 0;
    out->storage = payload;

    if (!payload) {
        return -1;
    }
    if (len == 0) {
        out->fields = calloc(1, sizeof(char *));
        return out->fields ? 0 : -1;
    }

    char **fields = calloc(RT_MAX_FIELDS, sizeof(char *));
    if (!fields) {
        return -1;
    }

    uint32_t pos = 0;
    int count = 0;
    while (pos < len) {
        if (count >= RT_MAX_FIELDS) {
            free(fields);
            return -1;
        }
        char *start = (char *)payload + pos;
        uint8_t *nul = memchr(payload + pos, '\0', len - pos);
        fields[count++] = start;
        if (!nul) {
            /* 마지막 필드가 NUL로 끝나지 않은 경우: 남은 전체를 필드로 본다. */
            payload[len] = '\0';
            break;
        }
        pos = (uint32_t)(nul - payload) + 1;
    }

    out->fields = fields;
    out->count = count;
    return 0;
}

void rt_fields_free(rt_fields_t *f)
{
    if (!f) {
        return;
    }
    free(f->fields);
    free(f->storage);
    f->fields = NULL;
    f->storage = NULL;
    f->count = 0;
}

const char *rt_fields_get(const rt_fields_t *f, int index)
{
    if (!f || !f->fields || index < 0 || index >= f->count) {
        return "";
    }
    return f->fields[index] ? f->fields[index] : "";
}

long long rt_fields_get_ll(const rt_fields_t *f, int index, long long fallback)
{
    const char *s = rt_fields_get(f, index);
    if (!*s) {
        return fallback;
    }
    char *end = NULL;
    errno = 0;
    long long v = strtoll(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') {
        return fallback;
    }
    return v;
}

int rt_fields_get_int(const rt_fields_t *f, int index, int fallback)
{
    long long v = rt_fields_get_ll(f, index, fallback);
    if (v < INT_MIN || v > INT_MAX) {
        return fallback;
    }
    return (int)v;
}

int rt_parse_file_chunk(const uint8_t *payload, uint32_t len,
                        uint32_t *transfer_id, uint64_t *offset,
                        const uint8_t **data, uint32_t *data_len)
{
    if (!payload || !transfer_id || !offset || !data || !data_len) {
        return -1;
    }
    if (len < 16) {
        return -1;
    }
    uint32_t tid = 0;
    memcpy(&tid, payload, 4);
    tid = ntohl(tid);

    uint32_t hi = 0, lo = 0;
    memcpy(&hi, payload + 4, 4);
    memcpy(&lo, payload + 8, 4);
    uint64_t off = ((uint64_t)ntohl(hi) << 32) | (uint64_t)ntohl(lo);

    uint32_t dlen = 0;
    memcpy(&dlen, payload + 12, 4);
    dlen = ntohl(dlen);
    if (dlen > RT_MAX_FRAME - 16 || 16u + dlen > len) {
        return -1;
    }

    *transfer_id = tid;
    *offset = off;
    *data = payload + 16;
    *data_len = dlen;
    return 0;
}
