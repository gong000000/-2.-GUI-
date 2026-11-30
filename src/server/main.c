/*
 * RetroTalk - server/main.c
 */
#include "server.h"

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_banner(const rt_config_t *cfg)
{
    printf(
        "============================================================\n"
        "  RetroTalk Server %s  ·  90s LAN Messenger\n"
        "============================================================\n"
        "  port   : %d\n"
        "  db     : %s\n"
        "  files  : %s\n"
        "  admin  : %s (이 아이디로 가입하면 관리자 권한)\n"
        "  console: users, rooms, stats, motd, kick, ban, shutdown\n"
        "============================================================\n",
        RT_VERSION, cfg->port, cfg->db_path, cfg->files_dir, cfg->admin_user);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            rt_config_print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--version") == 0) {
            printf("RetroTalk Server %s\n", RT_VERSION);
            return 0;
        }
    }

    rt_config_t cfg;
    char err[512] = {0};
    if (rt_config_load(&cfg, argc, argv, err, sizeof(err)) != 0) {
        fprintf(stderr, "설정 오류: %s\n", err);
        return 1;
    }

    rt_mkdir_p("data", 0755);
    rt_mkdir_p(cfg.files_dir, 0755);
    if (rt_log_init(cfg.log_path, cfg.log_level) != 0) {
        fprintf(stderr, "로그 파일을 열 수 없습니다: %s\n", cfg.log_path);
    }

    print_banner(&cfg);

    rt_server_t server;
    if (rt_server_init(&server, &cfg, err, sizeof(err)) != 0) {
        fprintf(stderr, "서버 초기화 실패: %s\n", err);
        RT_ERROR("server init failed: %s", err);
        rt_log_close();
        return 1;
    }

    RT_INFO("RetroTalk server %s starting", RT_VERSION);
    int rc = rt_server_run(&server);
    rt_server_destroy(&server);
    RT_INFO("RetroTalk server stopped (rc=%d)", rc);
    rt_log_close();
    return rc == 0 ? 0 : 1;
}
