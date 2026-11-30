/*
 * RetroTalk - log.h
 * 서버 로그. stderr와 파일에 동시에 기록한다.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_LOG_H
#define RT_LOG_H

typedef enum {
    RT_LOG_DEBUG = 0,
    RT_LOG_INFO  = 1,
    RT_LOG_WARN  = 2,
    RT_LOG_ERROR = 3
} rt_log_level_t;

int  rt_log_init(const char *path, rt_log_level_t level);
void rt_log_close(void);
void rt_log_set_level(rt_log_level_t level);
void rt_log(rt_log_level_t level, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

#define RT_DEBUG(...) rt_log(RT_LOG_DEBUG, __VA_ARGS__)
#define RT_INFO(...)  rt_log(RT_LOG_INFO,  __VA_ARGS__)
#define RT_WARN(...)  rt_log(RT_LOG_WARN,  __VA_ARGS__)
#define RT_ERROR(...) rt_log(RT_LOG_ERROR, __VA_ARGS__)

#endif /* RT_LOG_H */
