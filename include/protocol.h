/*
 * RetroTalk - protocol.h
 * 길이 기반 프레임과 NUL 구분 제어 필드를 구현한다.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_PROTOCOL_H
#define RT_PROTOCOL_H

#include "common.h"

#include <stdint.h>
#include <stddef.h>

/* proto_recv_frame() 반환값 */
#define RT_RECV_ERROR   (-1)
#define RT_RECV_CLOSED  0
#define RT_RECV_OK      1
#define RT_RECV_TIMEOUT 2

typedef struct {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} rt_pb_t;

typedef struct {
    char   **fields;
    int      count;
    uint8_t *storage;   /* fields_free()가 해제한다. */
} rt_fields_t;

void rt_pb_init(rt_pb_t *b);
void rt_pb_free(rt_pb_t *b);
int  rt_pb_add_str(rt_pb_t *b, const char *s);
int  rt_pb_add_u32(rt_pb_t *b, uint32_t v);
int  rt_pb_add_u64(rt_pb_t *b, uint64_t v);
int  rt_pb_add_bytes(rt_pb_t *b, const void *data, size_t len);

int  rt_send_frame(int fd, uint8_t type, const rt_pb_t *payload);
int  rt_send_fields(int fd, uint8_t type, const char **fields, int count);
int  rt_send_file_chunk(int fd, uint8_t type, uint32_t transfer_id,
                        uint64_t offset, const void *data, uint32_t data_len);

int  rt_recv_frame(int fd, uint8_t *type, uint8_t **payload, uint32_t *len);
void rt_free_frame(uint8_t *payload);

/*
 * payload의 소유권을 fields로 이전한다.
 * 성공 시 0, 실패 시 -1. fields_free()로 한 번에 해제한다.
 */
int  rt_fields_parse(uint8_t *payload, uint32_t len, rt_fields_t *out);
void rt_fields_free(rt_fields_t *f);
const char *rt_fields_get(const rt_fields_t *f, int index);
long long   rt_fields_get_ll(const rt_fields_t *f, int index, long long fallback);
int         rt_fields_get_int(const rt_fields_t *f, int index, int fallback);

int  rt_parse_file_chunk(const uint8_t *payload, uint32_t len,
                         uint32_t *transfer_id, uint64_t *offset,
                         const uint8_t **data, uint32_t *data_len);

#endif /* RT_PROTOCOL_H */
