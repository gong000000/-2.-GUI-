/*
 * RetroTalk - log.c
 * 스레드 안전한 서버 로거.
 */
#include "log.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static FILE *g_fp = NULL;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static rt_log_level_t g_level = RT_LOG_INFO;

static const char *level_name(rt_log_level_t level)
{
    switch (level) {
    case RT_LOG_DEBUG: return "DEBUG";
    case RT_LOG_INFO:  return "INFO ";
    case RT_LOG_WARN:  return "WARN ";
    case RT_LOG_ERROR: return "ERROR";
    default:           return "?????";
    }
}

int rt_log_init(const char *path, rt_log_level_t level)
{
    pthread_mutex_lock(&g_lock);
    g_level = level;
    if (g_fp) {
        fclose(g_fp);
        g_fp = NULL;
    }
    if (path && *path) {
        g_fp = fopen(path, "a");
        if (!g_fp) {
            pthread_mutex_unlock(&g_lock);
            return -1;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return 0;
}

void rt_log_close(void)
{
    pthread_mutex_lock(&g_lock);
    if (g_fp) {
        fclose(g_fp);
        g_fp = NULL;
    }
    pthread_mutex_unlock(&g_lock);
}

void rt_log_set_level(rt_log_level_t level)
{
    g_level = level;
}

void rt_log(rt_log_level_t level, const char *fmt, ...)
{
    if (level < g_level || !fmt) {
        return;
    }

    char timestamp[32];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &tm);

    pthread_mutex_lock(&g_lock);
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[%s] %s ", timestamp, level_name(level));
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);

    if (g_fp) {
        va_start(ap, fmt);
        fprintf(g_fp, "[%s] %s ", timestamp, level_name(level));
        vfprintf(g_fp, fmt, ap);
        fputc('\n', g_fp);
        fflush(g_fp);
        va_end(ap);
    }
    pthread_mutex_unlock(&g_lock);
}
