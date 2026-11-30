/*
 * RetroTalk - config.c
 * server.conf 및 명령행 옵션 파서.
 */
#include "server.h"

#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void rt_config_defaults(rt_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->port = RT_DEFAULT_PORT;
    rt_strlcpy(cfg->db_path, "data/retrotalk.db", sizeof(cfg->db_path));
    rt_strlcpy(cfg->files_dir, "data/files", sizeof(cfg->files_dir));
    rt_strlcpy(cfg->motd_path, "assets/motd.txt", sizeof(cfg->motd_path));
    rt_strlcpy(cfg->log_path, "data/retrotalk.log", sizeof(cfg->log_path));
    rt_strlcpy(cfg->admin_user, "admin", sizeof(cfg->admin_user));
    cfg->max_clients = RT_MAX_CLIENTS;
    cfg->log_level = RT_LOG_INFO;
}

static int parse_log_level(const char *s, rt_log_level_t *out)
{
    if (!s) return -1;
    if (strcasecmp(s, "debug") == 0) { *out = RT_LOG_DEBUG; return 0; }
    if (strcasecmp(s, "info") == 0)  { *out = RT_LOG_INFO;  return 0; }
    if (strcasecmp(s, "warn") == 0)  { *out = RT_LOG_WARN;  return 0; }
    if (strcasecmp(s, "error") == 0) { *out = RT_LOG_ERROR; return 0; }
    return -1;
}

static void set_err(char *err, size_t n, const char *fmt, ...)
{
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static int apply_key(rt_config_t *cfg, const char *key, const char *value,
                     char *err, size_t err_size)
{
    if (strcmp(key, "port") == 0) {
        int p = rt_parse_int(value, -1);
        if (p < 1 || p > 65535) {
            set_err(err, err_size, "port는 1~65535여야 합니다.");
            return -1;
        }
        cfg->port = p;
    } else if (strcmp(key, "db") == 0) {
        rt_strlcpy(cfg->db_path, value, sizeof(cfg->db_path));
    } else if (strcmp(key, "files") == 0) {
        rt_strlcpy(cfg->files_dir, value, sizeof(cfg->files_dir));
    } else if (strcmp(key, "motd") == 0) {
        rt_strlcpy(cfg->motd_path, value, sizeof(cfg->motd_path));
    } else if (strcmp(key, "log") == 0) {
        rt_strlcpy(cfg->log_path, value, sizeof(cfg->log_path));
    } else if (strcmp(key, "admin") == 0) {
        rt_strlcpy(cfg->admin_user, value, sizeof(cfg->admin_user));
    } else if (strcmp(key, "max_clients") == 0) {
        int n = rt_parse_int(value, -1);
        if (n < 1 || n > RT_MAX_CLIENTS) {
            set_err(err, err_size, "max_clients는 1~%d여야 합니다.", RT_MAX_CLIENTS);
            return -1;
        }
        cfg->max_clients = n;
    } else if (strcmp(key, "log_level") == 0) {
        if (parse_log_level(value, &cfg->log_level) != 0) {
            set_err(err, err_size, "log_level은 debug/info/warn/error 중 하나여야 합니다.");
            return -1;
        }
    } else {
        set_err(err, err_size, "알 수 없는 설정 키입니다: %s", key);
        return -1;
    }
    return 0;
}

static int load_file(rt_config_t *cfg, const char *path,
                     char *err, size_t err_size)
{
    FILE *fp = fopen(path, "r");
    if (!fp) {
        if (errno == ENOENT) {
            return 0;
        }
        set_err(err, err_size, "설정 파일을 열 수 없습니다: %s", path);
        return -1;
    }
    char line[1024];
    int line_no = 0;
    while (fgets(line, sizeof(line), fp)) {
        ++line_no;
        rt_trim(line);
        if (!line[0] || line[0] == '#' || line[0] == ';') {
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq) {
            fclose(fp);
            set_err(err, err_size, "%s:%d: key=value 형식이 아닙니다.", path, line_no);
            return -1;
        }
        *eq = '\0';
        char *key = line;
        char *value = eq + 1;
        rt_trim(key);
        rt_trim(value);
        if (apply_key(cfg, key, value, err, err_size) != 0) {
            fclose(fp);
            return -1;
        }
    }
    fclose(fp);
    return 0;
}

int rt_config_load(rt_config_t *cfg, int argc, char **argv,
                   char *err, size_t err_size)
{
    if (!cfg) return -1;
    rt_config_defaults(cfg);

    const char *config_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        }
    }

    if (config_path) {
        if (load_file(cfg, config_path, err, err_size) != 0) {
            return -1;
        }
    } else {
        /* 기본 server.conf가 있으면 읽는다. 없으면 무시. */
        load_file(cfg, "server.conf", err, err_size);
    }

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--config") == 0) {
            ++i;
            continue;
        }
        if (strncmp(arg, "--", 2) != 0) {
            set_err(err, err_size, "알 수 없는 인자입니다: %s", arg);
            return -1;
        }
        const char *key = arg + 2;
        if (i + 1 >= argc) {
            set_err(err, err_size, "%s 옵션에 값이 없습니다.", arg);
            return -1;
        }
        const char *value = argv[++i];
        if (apply_key(cfg, key, value, err, err_size) != 0) {
            return -1;
        }
    }

    if (!rt_validate_username(cfg->admin_user)) {
        set_err(err, err_size, "admin 사용자 이름이 올바르지 않습니다.");
        return -1;
    }
    return 0;
}

void rt_config_print_help(const char *prog)
{
    printf(
        "RetroTalk Server %s\n"
        "사용법: %s [옵션]\n\n"
        "옵션:\n"
        "  --config FILE       설정 파일 (기본: server.conf)\n"
        "  --port PORT         TCP 포트 (기본: %d)\n"
        "  --db FILE           SQLite DB 경로 (기본: data/retrotalk.db)\n"
        "  --files DIR         파일 저장 디렉터리 (기본: data/files)\n"
        "  --motd FILE         MOTD 파일 (기본: assets/motd.txt)\n"
        "  --log FILE          로그 파일 (기본: data/retrotalk.log)\n"
        "  --admin USER        관리자 아이디 (기본: admin)\n"
        "  --max-clients N     최대 동시 접속자 (기본: %d)\n"
        "  --log-level LEVEL   debug/info/warn/error\n"
        "  --help              이 도움말을 출력\n",
        RT_VERSION, prog, RT_DEFAULT_PORT, RT_MAX_CLIENTS);
}
