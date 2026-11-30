/*
 * RetroTalk - util.c
 * 문자열/시간/경로/입력 검증 유틸리티.
 */
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>

size_t rt_strlcpy(char *dst, const char *src, size_t dst_size)
{
    if (!dst || !src || dst_size == 0) {
        return 0;
    }
    size_t src_len = strlen(src);
    size_t copy = src_len < dst_size - 1 ? src_len : dst_size - 1;
    memcpy(dst, src, copy);
    dst[copy] = '\0';
    return src_len;
}

size_t rt_strlcat(char *dst, const char *src, size_t dst_size)
{
    if (!dst || !src || dst_size == 0) {
        return 0;
    }
    size_t dst_len = strlen(dst);
    if (dst_len >= dst_size) {
        return dst_size;
    }
    size_t src_len = strlen(src);
    size_t copy = src_len < dst_size - dst_len - 1 ? src_len : dst_size - dst_len - 1;
    memcpy(dst + dst_len, src, copy);
    dst[dst_len + copy] = '\0';
    return dst_len + src_len;
}

time_t rt_now(void)
{
    return time(NULL);
}

void rt_format_time(time_t t, char *buf, size_t size)
{
    if (!buf || size == 0) {
        return;
    }
    struct tm tm;
    if (!localtime_r(&t, &tm)) {
        rt_strlcpy(buf, "--:--:--", size);
        return;
    }
    strftime(buf, size, "%H:%M:%S", &tm);
}

void rt_format_datetime(time_t t, char *buf, size_t size)
{
    if (!buf || size == 0) {
        return;
    }
    struct tm tm;
    if (!localtime_r(&t, &tm)) {
        rt_strlcpy(buf, "----/--/-- --:--", size);
        return;
    }
    strftime(buf, size, "%Y/%m/%d %H:%M", &tm);
}

void rt_format_size(uint64_t bytes, char *buf, size_t size)
{
    if (!buf || size == 0) {
        return;
    }
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    double v = (double)bytes;
    if (v < kb) {
        snprintf(buf, size, "%llu B", (unsigned long long)bytes);
    } else if (v < mb) {
        snprintf(buf, size, "%.1f KB", v / kb);
    } else if (v < gb) {
        snprintf(buf, size, "%.1f MB", v / mb);
    } else {
        snprintf(buf, size, "%.1f GB", v / gb);
    }
}

int rt_mkdir_p(const char *path, int mode)
{
    if (!path || !*path) {
        return -1;
    }
    char tmp[PATH_MAX];
    if (rt_strlcpy(tmp, path, sizeof(tmp)) >= sizeof(tmp)) {
        return -1;
    }
    size_t len = strlen(tmp);
    if (len > 1 && (tmp[len - 1] == '/' || tmp[len - 1] == '\\')) {
        tmp[len - 1] = '\0';
    }
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = '\0';
            if (mkdir(tmp, (mode_t)mode) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = saved;
        }
    }
    if (mkdir(tmp, (mode_t)mode) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int rt_read_text_file(const char *path, char *buf, size_t size)
{
    if (!path || !buf || size == 0) {
        return -1;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    size_t n = fread(buf, 1, size - 1, fp);
    if (ferror(fp)) {
        fclose(fp);
        return -1;
    }
    buf[n] = '\0';
    fclose(fp);
    return (int)n;
}

void rt_trim(char *s)
{
    if (!s) {
        return;
    }
    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        ++start;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

int rt_parse_int(const char *s, int fallback)
{
    if (!s || !*s) {
        return fallback;
    }
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < INT_MIN || v > INT_MAX) {
        return fallback;
    }
    return (int)v;
}

long long rt_parse_ll(const char *s, long long fallback)
{
    if (!s || !*s) {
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

int rt_validate_username(const char *s)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len < 3 || len >= RT_MAX_USERNAME) {
        return 0;
    }
    if (!isalpha((unsigned char)s[0])) {
        return 0;
    }
    for (size_t i = 1; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '_' && c != '-') {
            return 0;
        }
    }
    if (strcasecmp(s, "retrobot") == 0 || strcasecmp(s, "system") == 0) {
        return 0;
    }
    return 1;
}

int rt_validate_password(const char *s)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len < 4 || len > 64) {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F) {
            return 0;
        }
    }
    return 1;
}

int rt_validate_nickname(const char *s)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len == 0 || len >= RT_MAX_NICKNAME) {
        return 0;
    }
    int has_graph = 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F) {
            return 0;
        }
        if (!isspace(c)) {
            has_graph = 1;
        }
    }
    return has_graph;
}

int rt_validate_room_name(const char *s)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len == 0 || len >= RT_MAX_ROOM_NAME) {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\') {
            return 0;
        }
    }
    return 1;
}

int rt_validate_text(const char *s, size_t max_len)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len == 0 || len >= max_len) {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n' || c == '\t') {
            continue;
        }
        if (c < 0x20 || c == 0x7F) {
            return 0;
        }
    }
    return 1;
}

int rt_validate_filename(const char *s)
{
    if (!s) {
        return 0;
    }
    size_t len = strlen(s);
    if (len == 0 || len >= RT_MAX_FILENAME) {
        return 0;
    }
    if (strcmp(s, ".") == 0 || strcmp(s, "..") == 0) {
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\') {
            return 0;
        }
    }
    return 1;
}

const char *rt_basename(const char *path)
{
    if (!path) {
        return "";
    }
    const char *base = path;
    for (const char *p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    return base;
}

int rt_sanitize_filename(const char *in, char *out, size_t out_size)
{
    if (!in || !out || out_size < 2) {
        return -1;
    }
    const char *base = rt_basename(in);
    if (!*base) {
        base = "file";
    }

    size_t j = 0;
    for (size_t i = 0; base[i] && j + 1 < out_size; ++i) {
        unsigned char c = (unsigned char)base[i];
        if (c < 0x20 || c == 0x7F ||
            c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            c = '_';
        }
        out[j++] = (char)c;
    }
    out[j] = '\0';

    /* 선행 '.' 제거: 숨김 파일/상위 경로 오용 방지 */
    size_t start = 0;
    while (out[start] == '.') {
        ++start;
    }
    if (start > 0) {
        memmove(out, out + start, strlen(out + start) + 1);
    }
    if (out[0] == '\0') {
        rt_strlcpy(out, "file", out_size);
    }

    /* UTF-8 멀티바이트 문자를 중간에서 자르지 않는다. */
    size_t len = strlen(out);
    while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80) {
        out[--len] = '\0';
    }
    return 0;
}
