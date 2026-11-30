/*
 * RetroTalk - session.c
 * 클라이언트 요청 디스패치와 채팅방/메시지 처리.
 */
#include "server.h"

#include "crypto.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static int require_login(rt_client_t *c)
{
    if (!c->logged_in) {
        rt_client_send_error(c, RT_ERR_AUTH, "먼저 로그인하세요.");
        return 0;
    }
    return 1;
}

static int field_room_id(const rt_fields_t *f, int index)
{
    return rt_fields_get_int(f, index, 0);
}

static int check_member(rt_client_t *c, int room_id)
{
    if (room_id <= 0 || !rt_db_is_member(&c->server->db, room_id, c->user_id)) {
        rt_client_send_error(c, RT_ERR_PERMISSION, "채팅방에 참여하고 있지 않습니다.");
        return 0;
    }
    return 1;
}

static void send_room_fields_except(rt_server_t *s, int room_id, uint8_t type,
                                    const char **fields, int count,
                                    int except_user_id)
{
    int *ids = NULL;
    int n = 0;
    if (rt_db_room_member_ids(&s->db, room_id, &ids, &n) != 0) {
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (ids[i] == except_user_id) continue;
        rt_client_t *c = rt_server_find_client(s, ids[i]);
        if (c) {
            rt_client_send_fields(c, type, fields, count);
            rt_client_unref(c);
        }
    }
    free(ids);
}

static void enter_room(rt_client_t *c, int room_id)
{
    rt_server_t *s = c->server;
    rt_room_t room;
    if (rt_db_get_room(&s->db, room_id, c->user_id, &room) != 0) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "채팅방을 찾을 수 없습니다.");
        return;
    }
    char idbuf[16];
    char members[16];
    snprintf(idbuf, sizeof(idbuf), "%d", room.id);
    snprintf(members, sizeof(members), "%d", room.member_count);
    const char *fields[7] = {
        idbuf, room.name, room.topic, room.owner_name,
        room.is_private ? "1" : "0", members, room.is_system ? "1" : "0"
    };
    rt_client_send_fields(c, RT_S2C_ROOM_JOINED, fields, 7);
    rt_server_send_history(s, c, room.id);
    rt_server_send_file_list(s, c, room.id);
    rt_server_send_room_users(s, c, room.id);
}

static void send_welcome(rt_client_t *c)
{
    rt_server_t *s = c->server;
    char idbuf[16];
    char rolebuf[8];
    char timebuf[32];
    snprintf(idbuf, sizeof(idbuf), "%d", c->user_id);
    snprintf(rolebuf, sizeof(rolebuf), "%d", c->role);
    snprintf(timebuf, sizeof(timebuf), "%lld", (long long)time(NULL));

    char motd[sizeof(s->motd)];
    pthread_mutex_lock(&s->motd_lock);
    rt_strlcpy(motd, s->motd, sizeof(motd));
    pthread_mutex_unlock(&s->motd_lock);

    const char *welcome[6] = {
        idbuf, c->username, c->nickname, rolebuf, motd, timebuf
    };
    rt_client_send_fields(c, RT_S2C_WELCOME, welcome, 6);

    rt_server_send_room_list(s, c);
    rt_server_send_user_list(s, c);

    /* 로비 멤버십 보장 */
    char err[256] = {0};
    rt_db_join_room(&s->db, s->lobby_id, c->user_id, "", err, sizeof(err));
    enter_room(c, s->lobby_id);
    rt_server_broadcast_room_users(s, s->lobby_id);
    rt_server_broadcast_user_list(s);
    rt_server_system_message(s, s->lobby_id, "%s님이 RetroNet에 접속했습니다.",
                             c->nickname);
}

static void handle_register(rt_client_t *c, const rt_fields_t *f)
{
    if (c->logged_in) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "이미 로그인되어 있습니다.");
        return;
    }
    if (f->count < 3) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "회원가입 필드가 부족합니다.");
        return;
    }
    const char *username = rt_fields_get(f, 0);
    const char *password = rt_fields_get(f, 1);
    const char *nickname = rt_fields_get(f, 2);

    rt_user_t user;
    memset(&user, 0, sizeof(user));
    char err[256] = {0};
    if (rt_db_register(&c->server->db, username, password, nickname,
                       &user, err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_AUTH, err[0] ? err : "회원가입 실패");
        return;
    }
    if (strcmp(username, c->server->cfg.admin_user) == 0) {
        rt_db_set_role(&c->server->db, user.id, RT_ROLE_ADMIN);
        user.role = RT_ROLE_ADMIN;
        RT_WARN("admin account registered: %s", username);
    }

    c->logged_in = 1;
    c->user_id = user.id;
    c->role = user.role;
    rt_strlcpy(c->username, user.username, sizeof(c->username));
    rt_strlcpy(c->nickname, user.nickname, sizeof(c->nickname));
    c->last_active = time(NULL);

    RT_INFO("register: %s (%s)", c->username, c->ip);
    send_welcome(c);
}

static void handle_login(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    if (c->logged_in) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "이미 로그인되어 있습니다.");
        return;
    }
    if (f->count < 2) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "로그인 필드가 부족합니다.");
        return;
    }

    rt_user_t user;
    memset(&user, 0, sizeof(user));
    char err[256] = {0};
    if (rt_db_login(&s->db, rt_fields_get(f, 0), rt_fields_get(f, 1),
                    &user, err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_AUTH, err[0] ? err : "로그인 실패");
        return;
    }

    /* 같은 계정의 기존 접속이 있으면 새 접속으로 교체한다. */
    rt_client_t *old = rt_server_find_client(s, user.id);
    if (old && old != c) {
        const char *why[1] = {"다른 곳에서 로그인했습니다."};
        rt_client_send_fields(old, RT_S2C_KICKED, why, 1);
        atomic_store(&old->closing, 1);
        shutdown(old->fd, SHUT_RDWR);
    }
    rt_client_unref(old);

    c->logged_in = 1;
    c->user_id = user.id;
    c->role = user.role;
    rt_strlcpy(c->username, user.username, sizeof(c->username));
    rt_strlcpy(c->nickname, user.nickname, sizeof(c->nickname));
    c->last_active = time(NULL);

    RT_INFO("login: %s (%s) role=%d", c->username, c->ip, c->role);
    send_welcome(c);
}

static void handle_room_create(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    if (f->count < 4) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "방 생성 필드가 부족합니다.");
        return;
    }
    const char *name = rt_fields_get(f, 0);
    const char *topic = rt_fields_get(f, 1);
    int is_private = rt_fields_get_int(f, 2, 0) ? 1 : 0;
    const char *password = rt_fields_get(f, 3);

    int room_id = 0;
    char err[256] = {0};
    if (rt_db_create_room(&s->db, name, topic, c->user_id, is_private,
                          password, &room_id, err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_DUPLICATE, err[0] ? err : "방 생성 실패");
        return;
    }

    rt_server_broadcast_room_list_all(s);
    enter_room(c, room_id);
    rt_server_broadcast_room_users(s, room_id);
    rt_server_system_message(s, room_id, "%s님이 '%s' 방을 만들었습니다.",
                             c->nickname, name);
    rt_client_send_ok(c, RT_C2S_ROOM_CREATE, "채팅방이 생성되었습니다.");
}

static void handle_room_join(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    int room_id = field_room_id(f, 0);
    const char *password = rt_fields_get(f, 1);
    if (room_id <= 0) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "잘못된 채팅방 번호입니다.");
        return;
    }
    char err[256] = {0};
    if (rt_db_join_room(&s->db, room_id, c->user_id, password,
                        err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_PERMISSION, err[0] ? err : "입장 실패");
        return;
    }
    enter_room(c, room_id);
    rt_server_send_room_list(s, c);
    rt_server_broadcast_room_users(s, room_id);
    rt_server_system_message(s, room_id, "%s님이 입장했습니다.", c->nickname);
}

static void handle_room_leave(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    int room_id = field_room_id(f, 0);
    if (room_id == s->lobby_id) {
        rt_client_send_error(c, RT_ERR_PERMISSION, "로비에서는 나갈 수 없습니다.");
        return;
    }
    if (!check_member(c, room_id)) {
        return;
    }
    if (rt_db_leave_room(&s->db, room_id, c->user_id) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "채팅방에서 나가지 못했습니다.");
        return;
    }
    rt_server_system_message(s, room_id, "%s님이 퇴장했습니다.", c->nickname);
    rt_server_broadcast_room_users(s, room_id);
    rt_server_send_room_list(s, c);
    enter_room(c, s->lobby_id);
}

static void handle_room_users(rt_client_t *c, const rt_fields_t *f)
{
    int room_id = field_room_id(f, 0);
    if (!check_member(c, room_id)) return;
    rt_server_send_room_users(c->server, c, room_id);
}

static void handle_whisper(rt_client_t *c, const char *rest)
{
    while (*rest == ' ') ++rest;
    char target_name[RT_MAX_USERNAME];
    size_t ti = 0;
    while (*rest && *rest != ' ' && ti + 1 < sizeof(target_name)) {
        target_name[ti++] = *rest++;
    }
    target_name[ti] = '\0';
    while (*rest == ' ') ++rest;

    if (!*target_name || !*rest) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "사용법: /w 아이디 메시지");
        return;
    }
    if (!rt_validate_text(rest, RT_MAX_TEXT)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "메시지가 올바르지 않습니다.");
        return;
    }

    rt_user_t target;
    if (rt_db_get_user_by_name(&c->server->db, target_name, &target) != 0) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "해당 사용자를 찾을 수 없습니다.");
        return;
    }
    rt_client_t *tc = rt_server_find_client(c->server, target.id);
    if (!tc) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "상대방이 오프라인입니다.");
        return;
    }

    char ts[32];
    snprintf(ts, sizeof(ts), "%lld", (long long)time(NULL));
    const char *fields[5] = {"0", c->nickname, target.nickname, ts, rest};
    rt_client_send_fields(c, RT_S2C_DM, fields, 5);
    if (tc != c) {
        rt_client_send_fields(tc, RT_S2C_DM, fields, 5);
    }
    rt_client_unref(tc);
    RT_INFO("whisper: %s -> %s", c->username, target.username);
}

static void handle_me(rt_client_t *c, int room_id, const char *action)
{
    rt_server_t *s = c->server;
    if (!rt_validate_text(action, RT_MAX_TEXT)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "메시지가 올바르지 않습니다.");
        return;
    }
    long long msg_id = 0;
    if (rt_db_insert_message(&s->db, room_id, c->user_id, RT_KIND_EMOTE,
                             action, 0, &msg_id) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "메시지 저장에 실패했습니다.");
        return;
    }
    rt_message_t m;
    memset(&m, 0, sizeof(m));
    m.id = msg_id;
    m.room_id = room_id;
    m.sender_id = c->user_id;
    rt_strlcpy(m.sender_name, c->nickname, sizeof(m.sender_name));
    m.kind = RT_KIND_EMOTE;
    m.created_at = time(NULL);
    rt_strlcpy(m.text, action, sizeof(m.text));
    rt_server_broadcast_chat(s, room_id, &m);
    rt_db_mark_read(&s->db, room_id, c->user_id, msg_id);
}

static void handle_nick(rt_client_t *c, const char *newnick)
{
    rt_server_t *s = c->server;
    if (!rt_validate_nickname(newnick)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "닉네임이 올바르지 않습니다.");
        return;
    }
    rt_user_t user;
    if (rt_db_get_user(&s->db, c->user_id, &user) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "사용자 정보를 읽지 못했습니다.");
        return;
    }
    char err[256] = {0};
    if (rt_db_update_profile(&s->db, c->user_id, newnick,
                             user.status, user.avatar, err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, err[0] ? err : "닉네임 변경 실패");
        return;
    }
    char oldnick[RT_MAX_NICKNAME];
    rt_strlcpy(oldnick, c->nickname, sizeof(oldnick));
    rt_strlcpy(c->nickname, newnick, sizeof(c->nickname));
    rt_client_send_ok(c, RT_C2S_PROFILE, "닉네임이 변경되었습니다.");
    rt_server_broadcast_user_list(s);
    rt_server_system_message(s, s->lobby_id, "%s님이 닉네임을 %s(으)로 바꿨습니다.",
                             oldnick, newnick);
}

static void handle_admin_text(rt_client_t *c, const char *text)
{
    char cmd[32] = {0};
    char arg1[256] = {0};
    char arg2[1024] = {0};
    const char *p = text + 1;
    while (*p == ' ') ++p;
    size_t ci = 0;
    while (*p && *p != ' ' && ci + 1 < sizeof(cmd)) cmd[ci++] = *p++;
    cmd[ci] = '\0';
    while (*p == ' ') ++p;

    if (strcasecmp(cmd, "motd") == 0) {
        rt_strlcpy(arg1, p, sizeof(arg1));
    } else if (strcasecmp(cmd, "kick") == 0 ||
               strcasecmp(cmd, "ban") == 0 ||
               strcasecmp(cmd, "unban") == 0) {
        size_t ai = 0;
        while (*p && *p != ' ' && ai + 1 < sizeof(arg1)) arg1[ai++] = *p++;
        arg1[ai] = '\0';
        while (*p == ' ') ++p;
        rt_strlcpy(arg2, p, sizeof(arg2));
    } else {
        rt_strlcpy(arg1, p, sizeof(arg1));
    }

    char reply[1024] = {0};
    if (rt_admin_execute(c->server, c, cmd, arg1, arg2,
                         reply, sizeof(reply)) != 0) {
        rt_client_send_error(c, RT_ERR_PERMISSION,
                             reply[0] ? reply : "관리자 권한이 필요합니다.");
        return;
    }
    rt_client_send_ok(c, RT_C2S_ADMIN, reply[0] ? reply : "완료");
}

static void handle_chat(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    int room_id = field_room_id(f, 0);
    const char *text = rt_fields_get(f, 1);
    if (!check_member(c, room_id)) return;
    if (!rt_validate_text(text, RT_MAX_TEXT)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "메시지가 올바르지 않습니다.");
        return;
    }

    if (strncmp(text, "/w ", 3) == 0) {
        handle_whisper(c, text + 3);
        return;
    }
    if (strncmp(text, "/me ", 4) == 0) {
        handle_me(c, room_id, text + 4);
        return;
    }
    if (strncmp(text, "/nick ", 6) == 0) {
        handle_nick(c, text + 6);
        return;
    }
    if (text[0] == '/') {
        const char *cmd = text + 1;
        if (strncasecmp(cmd, "kick", 4) == 0 ||
            strncasecmp(cmd, "ban", 3) == 0 ||
            strncasecmp(cmd, "unban", 5) == 0 ||
            strncasecmp(cmd, "motd", 4) == 0 ||
            strncasecmp(cmd, "shutdown", 8) == 0 ||
            strncasecmp(cmd, "admin", 5) == 0) {
            handle_admin_text(c, text);
            return;
        }
        if (room_id == s->lobby_id) {
            rt_bot_handle_message(s, c, room_id, text);
            return;
        }
        rt_client_send_error(c, RT_ERR_PROTOCOL,
                             "알 수 없는 명령입니다. /help를 입력해 보세요.");
        return;
    }

    long long msg_id = 0;
    if (rt_db_insert_message(&s->db, room_id, c->user_id, RT_KIND_CHAT,
                             text, 0, &msg_id) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "메시지 저장에 실패했습니다.");
        return;
    }
    rt_message_t m;
    memset(&m, 0, sizeof(m));
    m.id = msg_id;
    m.room_id = room_id;
    m.sender_id = c->user_id;
    rt_strlcpy(m.sender_name, c->nickname, sizeof(m.sender_name));
    m.kind = RT_KIND_CHAT;
    m.created_at = time(NULL);
    rt_strlcpy(m.text, text, sizeof(m.text));
    rt_server_broadcast_chat(s, room_id, &m);
    rt_db_mark_read(&s->db, room_id, c->user_id, msg_id);
}

static void handle_typing(rt_client_t *c, const rt_fields_t *f)
{
    int room_id = field_room_id(f, 0);
    if (!check_member(c, room_id)) return;
    char idbuf[16];
    snprintf(idbuf, sizeof(idbuf), "%d", room_id);
    const char *fields[2] = {idbuf, c->nickname};
    send_room_fields_except(c->server, room_id, RT_S2C_TYPING,
                            fields, 2, c->user_id);
}

static void handle_nudge(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    int room_id = field_room_id(f, 0);
    if (!check_member(c, room_id)) return;
    time_t now = time(NULL);
    if (c->last_nudge != 0 && now - c->last_nudge < RT_NUDGE_COOLDOWN) {
        char msg[128];
        snprintf(msg, sizeof(msg), "넛지는 %d초에 한 번만 보낼 수 있습니다.",
                 RT_NUDGE_COOLDOWN);
        rt_client_send_error(c, RT_ERR_RATE, msg);
        return;
    }
    c->last_nudge = now;

    char idbuf[16];
    snprintf(idbuf, sizeof(idbuf), "%d", room_id);
    const char *fields[2] = {c->nickname, idbuf};
    send_room_fields_except(s, room_id, RT_S2C_NUDGE, fields, 2, 0);
    rt_server_system_message(s, room_id, "*** %s님이 넛지를 보냈습니다! ***",
                             c->nickname);
}

static void handle_read(rt_client_t *c, const rt_fields_t *f)
{
    int room_id = field_room_id(f, 0);
    long long msg_id = rt_fields_get_ll(f, 1, 0);
    if (!check_member(c, room_id)) return;
    if (msg_id <= 0) return;
    rt_db_mark_read(&c->server->db, room_id, c->user_id, msg_id);
    char idbuf[16], msgbuf[32];
    snprintf(idbuf, sizeof(idbuf), "%d", room_id);
    snprintf(msgbuf, sizeof(msgbuf), "%lld", msg_id);
    const char *fields[3] = {idbuf, c->nickname, msgbuf};
    send_room_fields_except(c->server, room_id, RT_S2C_READ_STATE,
                            fields, 3, 0);
}

static void handle_history(rt_client_t *c, const rt_fields_t *f)
{
    int room_id = field_room_id(f, 0);
    long long before_id = rt_fields_get_ll(f, 1, 0);
    int limit = rt_fields_get_int(f, 2, 50);
    if (!check_member(c, room_id)) return;
    if (limit < 1 || limit > RT_MAX_HISTORY) limit = 50;
    rt_server_send_history_page(c->server, c, room_id, before_id, limit);
}

static void handle_profile(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    if (f->count < 3) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "프로필 필드가 부족합니다.");
        return;
    }
    const char *nickname = rt_fields_get(f, 0);
    const char *status = rt_fields_get(f, 1);
    const char *avatar = rt_fields_get(f, 2);
    if (!rt_validate_nickname(nickname)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "닉네임이 올바르지 않습니다.");
        return;
    }
    if (strlen(status) >= RT_MAX_STATUS || strlen(avatar) >= RT_MAX_AVATAR) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "프로필 값이 너무 깁니다.");
        return;
    }
    char err[256] = {0};
    if (rt_db_update_profile(&s->db, c->user_id, nickname, status, avatar,
                             err, sizeof(err)) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, err[0] ? err : "프로필 저장 실패");
        return;
    }
    rt_strlcpy(c->nickname, nickname, sizeof(c->nickname));
    rt_client_send_ok(c, RT_C2S_PROFILE, "프로필이 저장되었습니다.");
    rt_server_broadcast_user_list(s);
    rt_server_broadcast_room_users(s, s->lobby_id);
}

static void handle_dm(rt_client_t *c, const rt_fields_t *f)
{
    const char *target_name = rt_fields_get(f, 0);
    const char *text = rt_fields_get(f, 1);
    if (!rt_validate_text(text, RT_MAX_TEXT)) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "메시지가 올바르지 않습니다.");
        return;
    }
    rt_user_t target;
    if (rt_db_get_user_by_name(&c->server->db, target_name, &target) != 0) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "해당 사용자를 찾을 수 없습니다.");
        return;
    }
    rt_client_t *tc = rt_server_find_client(c->server, target.id);
    if (!tc) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "상대방이 오프라인입니다.");
        return;
    }
    char ts[32];
    snprintf(ts, sizeof(ts), "%lld", (long long)time(NULL));
    const char *fields[5] = {"0", c->nickname, target.nickname, ts, text};
    rt_client_send_fields(c, RT_S2C_DM, fields, 5);
    if (tc != c) {
        rt_client_send_fields(tc, RT_S2C_DM, fields, 5);
    }
    rt_client_unref(tc);
}

void rt_session_handle(rt_client_t *c, uint8_t type,
                       uint8_t *payload, uint32_t len)
{
    if (!c || !payload) {
        free(payload);
        return;
    }
    rt_server_t *s = c->server;

    if (type == RT_C2S_FILE_UPLOAD_CHUNK) {
        if (!require_login(c)) {
            free(payload);
            return;
        }
        rt_files_upload_chunk(c, payload, len);
        free(payload);
        return;
    }

    rt_fields_t f;
    if (rt_fields_parse(payload, len, &f) != 0) {
        free(payload);
        rt_client_send_error(c, RT_ERR_PROTOCOL, "프레임 필드를 해석할 수 없습니다.");
        return;
    }

    if (!c->logged_in &&
        type != RT_C2S_REGISTER && type != RT_C2S_LOGIN &&
        type != RT_C2S_PING && type != RT_C2S_LOGOUT) {
        rt_client_send_error(c, RT_ERR_AUTH, "먼저 로그인하세요.");
        rt_fields_free(&f);
        return;
    }

    switch (type) {
    case RT_C2S_REGISTER:          handle_register(c, &f); break;
    case RT_C2S_LOGIN:             handle_login(c, &f); break;
    case RT_C2S_LOGOUT:
        rt_client_send_ok(c, type, "로그아웃합니다.");
        atomic_store(&c->closing, 1);
        shutdown(c->fd, SHUT_RDWR);
        break;
    case RT_C2S_PING: {
        char ts[32];
        snprintf(ts, sizeof(ts), "%lld", (long long)time(NULL));
        const char *fields[1] = {ts};
        rt_client_send_fields(c, RT_S2C_PONG, fields, 1);
        break;
    }
    case RT_C2S_ROOM_LIST:         rt_server_send_room_list(s, c); break;
    case RT_C2S_ROOM_CREATE:       handle_room_create(c, &f); break;
    case RT_C2S_ROOM_JOIN:         handle_room_join(c, &f); break;
    case RT_C2S_ROOM_LEAVE:        handle_room_leave(c, &f); break;
    case RT_C2S_ROOM_USERS:        handle_room_users(c, &f); break;
    case RT_C2S_CHAT:              handle_chat(c, &f); break;
    case RT_C2S_TYPING:            handle_typing(c, &f); break;
    case RT_C2S_NUDGE:             handle_nudge(c, &f); break;
    case RT_C2S_READ:              handle_read(c, &f); break;
    case RT_C2S_HISTORY:           handle_history(c, &f); break;
    case RT_C2S_PROFILE:           handle_profile(c, &f); break;
    case RT_C2S_DM:                handle_dm(c, &f); break;
    case RT_C2S_FILE_LIST: {
        int room_id = field_room_id(&f, 0);
        if (check_member(c, room_id)) {
            rt_server_send_file_list(s, c, room_id);
        }
        break;
    }
    case RT_C2S_FILE_UPLOAD_BEGIN: rt_files_upload_begin(c, &f); break;
    case RT_C2S_FILE_UPLOAD_END:   rt_files_upload_end(c, &f); break;
    case RT_C2S_FILE_DOWNLOAD:     rt_files_download_begin(c, &f); break;
    case RT_C2S_FILE_CANCEL: {
        uint32_t transfer_id = (uint32_t)rt_fields_get_ll(&f, 0, 0);
        rt_files_cancel(s, c->user_id, transfer_id);
        break;
    }
    case RT_C2S_ADMIN: {
        if (c->role != RT_ROLE_ADMIN) {
            rt_client_send_error(c, RT_ERR_PERMISSION, "관리자만 사용할 수 있습니다.");
            break;
        }
        char reply[1024] = {0};
        if (rt_admin_execute(s, c, rt_fields_get(&f, 0), rt_fields_get(&f, 1),
                             rt_fields_get(&f, 2), reply, sizeof(reply)) != 0) {
            rt_client_send_error(c, RT_ERR_PERMISSION,
                                 reply[0] ? reply : "명령 실행 실패");
        } else {
            rt_client_send_ok(c, type, reply[0] ? reply : "완료");
        }
        break;
    }
    default:
        rt_client_send_error(c, RT_ERR_PROTOCOL, "알 수 없는 프레임 타입입니다.");
        break;
    }
    rt_fields_free(&f);
}
