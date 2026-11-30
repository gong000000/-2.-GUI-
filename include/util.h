/*
 * RetroTalk - util.h
 * 문자열, 시간, 파일 경로, 입력 검증 유틸리티.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_UTIL_H
#define RT_UTIL_H

#include "common.h"

#include <stddef.h>
#include <stdint.h>
#include <time.h>

size_t rt_strlcpy(char *dst, const char *src, size_t dst_size);
size_t rt_strlcat(char *dst, const char *src, size_t dst_size);

time_t rt_now(void);
void   rt_format_time(time_t t, char *buf, size_t size);
void   rt_format_datetime(time_t t, char *buf, size_t size);
void   rt_format_size(uint64_t bytes, char *buf, size_t size);

int  rt_mkdir_p(const char *path, int mode);
int  rt_read_text_file(const char *path, char *buf, size_t size);

void rt_trim(char *s);
int  rt_parse_int(const char *s, int fallback);
long long rt_parse_ll(const char *s, long long fallback);

int  rt_validate_username(const char *s);
int  rt_validate_password(const char *s);
int  rt_validate_nickname(const char *s);
int  rt_validate_room_name(const char *s);
int  rt_validate_text(const char *s, size_t max_len);
int  rt_validate_filename(const char *s);

/*
 * 경로 요소를 안전한 파일명으로 바꾼다.
 * 디렉터리 구분자와 위험 문자를 '_'로 치환하고, 선행 '.'을 제거한다.
 */
int  rt_sanitize_filename(const char *in, char *out, size_t out_size);

const char *rt_basename(const char *path);

#endif /* RT_UTIL_H */
