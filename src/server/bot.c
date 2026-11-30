/*
 * RetroTalk - bot.c
 * 서버 내장 RetroBot. 외부 API 없이 동작하는 90년대 감성 커맨드 봇.
 */
#include "server.h"

#include "crypto.h"
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static unsigned bot_random(unsigned bound)
{
    if (bound == 0) return 0;
    uint32_t v = 0;
    if (rt_random_bytes(&v, sizeof(v)) != 0) {
        return (unsigned)(time(NULL) ^ (uintptr_t)&v) % bound;
    }
    return (unsigned)(v % bound);
}

static void bot_say(rt_server_t *s, int room_id, const char *fmt, ...)
{
    char text[RT_MAX_TEXT];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);

    long long msg_id = 0;
    if (rt_db_insert_message(&s->db, room_id, s->bot_id, RT_KIND_CHAT,
                             text, 0, &msg_id) != 0) {
        return;
    }
    rt_message_t m;
    memset(&m, 0, sizeof(m));
    m.id = msg_id;
    m.room_id = room_id;
    m.sender_id = s->bot_id;
    rt_strlcpy(m.sender_name, "RetroBot", sizeof(m.sender_name));
    m.kind = RT_KIND_CHAT;
    m.created_at = time(NULL);
    rt_strlcpy(m.text, text, sizeof(m.text));
    rt_server_broadcast_chat(s, room_id, &m);
}

static void bot_help(rt_server_t *s, int room_id)
{
    bot_say(s, room_id,
            "RetroBot 명령어\n"
            "  /help            이 도움말\n"
            "  /time            서버 시각\n"
            "  /roll [NdM]      주사위 (예: /roll 2d6)\n"
            "  /8ball 질문      매직 8볼\n"
            "  /joke            레트로 농담\n"
            "  /who             이 방의 접속자\n"
            "  /motd            오늘의 메시지\n"
            "  /me 동작         이모트\n"
            "  /w 아이디 메시지  귓속말\n"
            "  /nick 새닉네임    닉네임 변경");
}

static void bot_roll(rt_server_t *s, int room_id, const char *arg)
{
    int dice = 1, sides = 6;
    if (arg && *arg) {
        char *end = NULL;
        long n = strtol(arg, &end, 10);
        if (end && (*end == 'd' || *end == 'D')) {
            long m = strtol(end + 1, NULL, 10);
            if (n >= 1 && n <= 10) dice = (int)n;
            if (m >= 2 && m <= 100) sides = (int)m;
        } else if (n >= 2 && n <= 100) {
            sides = (int)n;
        }
    }
    int total = 0;
    char detail[512] = {0};
    size_t used = 0;
    for (int i = 0; i < dice; ++i) {
        int v = (int)bot_random((unsigned)sides) + 1;
        total += v;
        used += (size_t)snprintf(detail + used, sizeof(detail) - used,
                                 "%s%d", i ? " + " : "", v);
        if (used >= sizeof(detail)) break;
    }
    bot_say(s, room_id, "🎲 %dd%d → %s = %d", dice, sides, detail, total);
}

static void bot_8ball(rt_server_t *s, int room_id, const char *question)
{
    if (!question || !*question) {
        bot_say(s, room_id, "질문을 입력하세요. 예: /8ball 오늘 과제 끝날까?");
        return;
    }
    static const char *answers[] = {
        "그래, 확실해.", "글쎄, 다시 물어봐.", "절대 안 돼.",
        "가능성이 높아.", "56k 모뎀처럼 느리지만 올 거야.",
        "운이 좋으면 되겠지.", "지금은 아니야.", "당연하지!"
    };
    const int n = (int)(sizeof(answers) / sizeof(answers[0]));
    bot_say(s, room_id, "🎱 %s", answers[bot_random((unsigned)n)]);
}

static void bot_joke(rt_server_t *s, int room_id)
{
    static const char *jokes[] = {
        "왜 90년대 컴퓨터는 추웠을까? 창(Windows)을 열어 놨으니까.",
        "모뎀이 하는 말은? 삐-삐-삐-끼이익.",
        "Ctrl+Alt+Del이 취미인 사람은? 컴퓨터 선생님.",
        "플로피 디스크가 운동을 하면? 디스켓.",
        "이 메신저는 56k인데 왜 빠르냐고? 상대가 같은 방에 있으니까."
    };
    const int n = (int)(sizeof(jokes) / sizeof(jokes[0]));
    bot_say(s, room_id, "😄 %s", jokes[bot_random((unsigned)n)]);
}

static void bot_who(rt_server_t *s, rt_client_t *c, int room_id)
{
    (void)c;
    rt_user_t *users = NULL;
    int n = 0;
    if (rt_db_room_users(&s->db, room_id, &users, &n) != 0) {
        bot_say(s, room_id, "접속자 목록을 읽지 못했습니다.");
        return;
    }
    char list[2048] = {0};
    size_t used = 0;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if (users[i].id != s->bot_id && !rt_server_is_online(s, users[i].id)) {
            continue;
        }
        used += (size_t)snprintf(list + used, sizeof(list) - used,
                                 "%s%s", count ? ", " : "",
                                 users[i].nickname);
        ++count;
        if (used >= sizeof(list)) break;
    }
    rt_db_free_users(users);
    bot_say(s, room_id, "👥 이 방의 접속자 (%d명): %s",
            count, count ? list : "없음");
}

void rt_bot_handle_message(rt_server_t *s, rt_client_t *c, int room_id,
                           const char *text)
{
    if (!s || !c || !text || text[0] != '/') {
        return;
    }
    const char *p = text + 1;
    while (*p == ' ') ++p;
    char cmd[32] = {0};
    size_t ci = 0;
    while (*p && *p != ' ' && ci + 1 < sizeof(cmd)) {
        cmd[ci++] = *p++;
    }
    cmd[ci] = '\0';
    while (*p == ' ') ++p;
    const char *arg = p;

    if (strcasecmp(cmd, "help") == 0) {
        bot_help(s, room_id);
    } else if (strcasecmp(cmd, "time") == 0) {
        char when[64];
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
        bot_say(s, room_id, "🕰️ 서버 시각: %s", when);
    } else if (strcasecmp(cmd, "roll") == 0) {
        bot_roll(s, room_id, arg);
    } else if (strcasecmp(cmd, "8ball") == 0) {
        bot_8ball(s, room_id, arg);
    } else if (strcasecmp(cmd, "joke") == 0) {
        bot_joke(s, room_id);
    } else if (strcasecmp(cmd, "who") == 0) {
        bot_who(s, c, room_id);
    } else if (strcasecmp(cmd, "motd") == 0) {
        char motd[sizeof(s->motd)];
        pthread_mutex_lock(&s->motd_lock);
        rt_strlcpy(motd, s->motd, sizeof(motd));
        pthread_mutex_unlock(&s->motd_lock);
        bot_say(s, room_id, "📜 %s", motd);
    } else {
        bot_say(s, room_id,
                "알 수 없는 명령입니다: /%s\n/help 를 입력해 보세요.", cmd);
    }
}
