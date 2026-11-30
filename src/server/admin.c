/*
 * RetroTalk - admin.c
 * 관리자 명령과 서버 콘솔.
 */
#include "server.h"

#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static void set_reply(char *reply, size_t size, const char *fmt, ...)
{
    if (!reply || size == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(reply, size, fmt, ap);
    va_end(ap);
}

static int kick_client(rt_server_t *s, int user_id, const char *reason)
{
    rt_client_t *c = rt_server_find_client(s, user_id);
    if (!c) return 0;
    const char *fields[1] = {reason};
    rt_client_send_fields(c, RT_S2C_KICKED, fields, 1);
    atomic_store(&c->closing, 1);
    shutdown(c->fd, SHUT_RDWR);
    rt_client_unref(c);
    return 1;
}

static void format_uptime(time_t seconds, char *buf, size_t size)
{
    long s = (long)seconds;
    if (s < 0) s = 0;
    long d = s / 86400;
    long h = (s % 86400) / 3600;
    long m = (s % 3600) / 60;
    snprintf(buf, size, "%ld일 %02ld:%02ld", d, h, m);
}

int rt_admin_execute(rt_server_t *s, rt_client_t *c,
                     const char *command, const char *arg1, const char *arg2,
                     char *reply, size_t reply_size)
{
    if (!s || !command || !reply) return -1;
    (void)arg2;
    if (c && c->role != RT_ROLE_ADMIN) {
        set_reply(reply, reply_size, "관리자만 사용할 수 있습니다.");
        return -1;
    }

    if (strcasecmp(command, "help") == 0 || strcasecmp(command, "admin") == 0) {
        set_reply(reply, reply_size,
                  "관리자 명령: users, rooms, stats, motd [text], "
                  "kick <user>, ban <user>, unban <user>, shutdown");
        return 0;
    }

    if (strcasecmp(command, "users") == 0) {
        rt_user_t *users = NULL;
        int n = 0;
        if (rt_db_list_users(&s->db, &users, &n) != 0) {
            set_reply(reply, reply_size, "사용자 목록을 읽지 못했습니다.");
            return -1;
        }
        size_t used = 0;
        used += (size_t)snprintf(reply + used, reply_size - used,
                                 "사용자 %d명, 접속 %d명\n", n,
                                 rt_server_count_online(s));
        for (int i = 0; i < n && used < reply_size; ++i) {
            used += (size_t)snprintf(reply + used, reply_size - used,
                                     "%s%s%s\n",
                                     users[i].username,
                                     users[i].id == s->bot_id ? " (bot)" : "",
                                     rt_server_is_online(s, users[i].id) ? " ●" : " ○");
        }
        rt_db_free_users(users);
        return 0;
    }

    if (strcasecmp(command, "rooms") == 0) {
        rt_room_t *rooms = NULL;
        int n = 0;
        if (rt_db_list_rooms(&s->db, c ? c->user_id : 0, &rooms, &n) != 0) {
            set_reply(reply, reply_size, "채팅방 목록을 읽지 못했습니다.");
            return -1;
        }
        size_t used = 0;
        used += (size_t)snprintf(reply + used, reply_size - used,
                                 "채팅방 %d개\n", n);
        for (int i = 0; i < n && used < reply_size; ++i) {
            used += (size_t)snprintf(reply + used, reply_size - used,
                                     "#%s (%d명)%s\n",
                                     rooms[i].name, rooms[i].member_count,
                                     rooms[i].is_private ? " [비공개]" : "");
        }
        rt_db_free_rooms(rooms);
        return 0;
    }

    if (strcasecmp(command, "stats") == 0) {
        char up[64];
        format_uptime(time(NULL) - s->started_at, up, sizeof(up));
        set_reply(reply, reply_size,
                  "RetroTalk %s | 가동 %s | 사용자 %d | 방 %d | 접속 %d | 최대 %d",
                  RT_VERSION, up, rt_db_count_users(&s->db),
                  rt_db_count_rooms(&s->db), rt_server_count_online(s),
                  s->cfg.max_clients);
        return 0;
    }

    if (strcasecmp(command, "motd") == 0) {
        if (!arg1 || !*arg1) {
            char motd[sizeof(s->motd)];
            pthread_mutex_lock(&s->motd_lock);
            rt_strlcpy(motd, s->motd, sizeof(motd));
            pthread_mutex_unlock(&s->motd_lock);
            set_reply(reply, reply_size, "현재 MOTD:\n%s", motd);
            return 0;
        }
        pthread_mutex_lock(&s->motd_lock);
        rt_strlcpy(s->motd, arg1, sizeof(s->motd));
        pthread_mutex_unlock(&s->motd_lock);
        rt_server_broadcast_motd(s);
        set_reply(reply, reply_size, "MOTD를 변경했습니다.");
        return 0;
    }

    if (strcasecmp(command, "kick") == 0) {
        if (!arg1 || !*arg1) {
            set_reply(reply, reply_size, "사용법: /kick 아이디");
            return -1;
        }
        rt_user_t user;
        if (rt_db_get_user_by_name(&s->db, arg1, &user) != 0) {
            set_reply(reply, reply_size, "사용자를 찾을 수 없습니다: %s", arg1);
            return -1;
        }
        if (user.id == s->bot_id) {
            set_reply(reply, reply_size, "RetroBot은 퇴장시킬 수 없습니다.");
            return -1;
        }
        if (c && user.id == c->user_id) {
            set_reply(reply, reply_size, "자기 자신은 퇴장시킬 수 없습니다.");
            return -1;
        }
        if (!kick_client(s, user.id, "관리자에 의해 퇴장되었습니다.")) {
            set_reply(reply, reply_size, "%s님은 접속 중이 아닙니다.", user.nickname);
            return -1;
        }
        rt_server_system_message(s, s->lobby_id,
                                 "%s님이 관리자에 의해 퇴장되었습니다.",
                                 user.nickname);
        set_reply(reply, reply_size, "%s님을 퇴장시켰습니다.", user.nickname);
        return 0;
    }

    if (strcasecmp(command, "ban") == 0) {
        if (!arg1 || !*arg1) {
            set_reply(reply, reply_size, "사용법: /ban 아이디");
            return -1;
        }
        rt_user_t user;
        if (rt_db_get_user_by_name(&s->db, arg1, &user) != 0) {
            set_reply(reply, reply_size, "사용자를 찾을 수 없습니다: %s", arg1);
            return -1;
        }
        if (user.id == s->bot_id || strcmp(user.username, s->cfg.admin_user) == 0) {
            set_reply(reply, reply_size, "이 계정은 차단할 수 없습니다.");
            return -1;
        }
        if (c && user.id == c->user_id) {
            set_reply(reply, reply_size, "자기 자신은 차단할 수 없습니다.");
            return -1;
        }
        rt_db_set_ban(&s->db, user.id, 1);
        kick_client(s, user.id, "관리자에 의해 차단되었습니다.");
        rt_server_system_message(s, s->lobby_id,
                                 "%s님이 관리자에 의해 차단되었습니다.",
                                 user.nickname);
        set_reply(reply, reply_size, "%s님을 차단했습니다.", user.nickname);
        return 0;
    }

    if (strcasecmp(command, "unban") == 0) {
        if (!arg1 || !*arg1) {
            set_reply(reply, reply_size, "사용법: /unban 아이디");
            return -1;
        }
        rt_user_t user;
        if (rt_db_get_user_by_name(&s->db, arg1, &user) != 0) {
            set_reply(reply, reply_size, "사용자를 찾을 수 없습니다: %s", arg1);
            return -1;
        }
        rt_db_set_ban(&s->db, user.id, 0);
        set_reply(reply, reply_size, "%s님의 차단을 해제했습니다.", user.nickname);
        return 0;
    }

    if (strcasecmp(command, "shutdown") == 0) {
        set_reply(reply, reply_size, "서버를 종료합니다.");
        RT_WARN("shutdown requested by %s", c ? c->username : "console");
        rt_server_request_shutdown(s);
        return 0;
    }

    set_reply(reply, reply_size, "알 수 없는 관리자 명령입니다: %s", command);
    return -1;
}

static void split_command(char *line, char **cmd, char **arg1, char **arg2)
{
    *cmd = line;
    char *sp = strchr(line, ' ');
    if (!sp) {
        *arg1 = "";
        *arg2 = "";
        return;
    }
    *sp = '\0';
    *arg1 = sp + 1;
    while (**arg1 == ' ') ++*arg1;
    *arg2 = "";
    if (strcasecmp(*cmd, "motd") == 0) {
        /* motd는 나머지 전체를 텍스트로 쓴다. */
        return;
    }
    sp = strchr(*arg1, ' ');
    if (sp) {
        *sp = '\0';
        *arg2 = sp + 1;
        while (**arg2 == ' ') ++*arg2;
    }
}

void *rt_admin_console(void *arg)
{
    rt_server_t *s = arg;
    printf("\nRetroTalk 관리자 콘솔. 'help'를 입력하세요.\n> ");
    fflush(stdout);

    char line[2048];
    while (fgets(line, sizeof(line), stdin)) {
        rt_trim(line);
        if (!*line) {
            printf("> ");
            fflush(stdout);
            continue;
        }
        char *cmd, *arg1, *arg2;
        split_command(line, &cmd, &arg1, &arg2);
        char reply[4096] = {0};
        if (rt_admin_execute(s, NULL, cmd, arg1, arg2,
                             reply, sizeof(reply)) != 0 && !reply[0]) {
            snprintf(reply, sizeof(reply), "명령 실패");
        }
        printf("%s\n> ", reply);
        fflush(stdout);
        if (strcasecmp(cmd, "shutdown") == 0) {
            break;
        }
    }
    return NULL;
}
