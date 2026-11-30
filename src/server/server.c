/*
 * RetroTalk - server.c
 * TCP 서버, 클라이언트 수명주기, 브로드캐스트.
 */
#include "server.h"

#include "util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static rt_server_t *g_signal_server = NULL;

static void on_signal(int sig)
{
    (void)sig;
    if (!g_signal_server) {
        return;
    }
    atomic_store(&g_signal_server->running, 0);
    int fd = g_signal_server->wake_pipe[1];
    if (fd >= 0) {
        char b = 'x';
        ssize_t n = write(fd, &b, 1);
        (void)n;
    }
}

static void ensure_parent_dir(const char *path)
{
    if (!path) return;
    char tmp[PATH_MAX];
    rt_strlcpy(tmp, path, sizeof(tmp));
    char *slash = strrchr(tmp, '/');
    if (!slash) {
        slash = strrchr(tmp, '\\');
    }
    if (!slash || slash == tmp) {
        return;
    }
    *slash = '\0';
    rt_mkdir_p(tmp, 0755);
}

typedef struct {
    rt_client_t **items;
    int           count;
} client_snapshot_t;

static client_snapshot_t snapshot_clients(rt_server_t *s, int logged_only)
{
    client_snapshot_t snap = {0};
    pthread_mutex_lock(&s->clients_lock);
    int n = 0;
    for (rt_client_t *c = s->clients; c; c = c->next) {
        if (logged_only && !c->logged_in) continue;
        ++n;
    }
    if (n > 0) {
        snap.items = calloc((size_t)n, sizeof(*snap.items));
        if (snap.items) {
            int i = 0;
            for (rt_client_t *c = s->clients; c && i < n; c = c->next) {
                if (logged_only && !c->logged_in) continue;
                snap.items[i++] = rt_client_ref(c);
            }
            snap.count = i;
        }
    }
    pthread_mutex_unlock(&s->clients_lock);
    return snap;
}

static void free_snapshot(client_snapshot_t *snap)
{
    if (!snap) return;
    for (int i = 0; i < snap->count; ++i) {
        rt_client_unref(snap->items[i]);
    }
    free(snap->items);
    snap->items = NULL;
    snap->count = 0;
}

rt_client_t *rt_client_ref(rt_client_t *c)
{
    if (!c) return NULL;
    atomic_fetch_add(&c->refcount, 1);
    return c;
}

void rt_client_unref(rt_client_t *c)
{
    if (!c) return;
    if (atomic_fetch_sub(&c->refcount, 1) == 1) {
        if (c->fd >= 0) {
            close(c->fd);
            c->fd = -1;
        }
        pthread_mutex_destroy(&c->send_lock);
        free(c);
    }
}

int rt_client_send(rt_client_t *c, uint8_t type, const rt_pb_t *payload)
{
    if (!c || atomic_load(&c->closing)) {
        return -1;
    }
    pthread_mutex_lock(&c->send_lock);
    int rc = -1;
    if (!atomic_load(&c->closing) && c->fd >= 0) {
        rc = rt_send_frame(c->fd, type, payload);
        if (rc != 0) {
            atomic_store(&c->closing, 1);
        }
    }
    pthread_mutex_unlock(&c->send_lock);
    return rc;
}

int rt_client_send_fields(rt_client_t *c, uint8_t type,
                          const char **fields, int count)
{
    rt_pb_t b;
    rt_pb_init(&b);
    for (int i = 0; i < count; ++i) {
        if (rt_pb_add_str(&b, fields[i] ? fields[i] : "") != 0) {
            rt_pb_free(&b);
            return -1;
        }
    }
    int rc = rt_client_send(c, type, &b);
    rt_pb_free(&b);
    return rc;
}

void rt_client_send_error(rt_client_t *c, int code, const char *msg)
{
    char code_buf[16];
    snprintf(code_buf, sizeof(code_buf), "%d", code);
    const char *fields[2] = {code_buf, msg ? msg : "오류"};
    rt_client_send_fields(c, RT_S2C_ERROR, fields, 2);
}

void rt_client_send_ok(rt_client_t *c, uint8_t request_type, const char *msg)
{
    char type_buf[8];
    snprintf(type_buf, sizeof(type_buf), "%u", request_type);
    const char *fields[2] = {type_buf, msg ? msg : "OK"};
    rt_client_send_fields(c, RT_S2C_OK, fields, 2);
}

rt_client_t *rt_server_find_client(rt_server_t *s, int user_id)
{
    if (!s || user_id <= 0) return NULL;
    rt_client_t *found = NULL;
    pthread_mutex_lock(&s->clients_lock);
    for (rt_client_t *c = s->clients; c; c = c->next) {
        if (c->logged_in && c->user_id == user_id && !atomic_load(&c->closing)) {
            found = rt_client_ref(c);
            break;
        }
    }
    pthread_mutex_unlock(&s->clients_lock);
    return found;
}

int rt_server_is_online(rt_server_t *s, int user_id)
{
    rt_client_t *c = rt_server_find_client(s, user_id);
    if (!c) return 0;
    rt_client_unref(c);
    return 1;
}

int rt_server_count_online(rt_server_t *s)
{
    int n = 0;
    pthread_mutex_lock(&s->clients_lock);
    for (rt_client_t *c = s->clients; c; c = c->next) {
        if (c->logged_in && !atomic_load(&c->closing)) ++n;
    }
    pthread_mutex_unlock(&s->clients_lock);
    return n;
}

static int build_user_list(rt_server_t *s, rt_pb_t *b)
{
    rt_user_t *users = NULL;
    int n = 0;
    if (rt_db_list_users(&s->db, &users, &n) != 0) {
        return -1;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", n);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof(buf), "%d", users[i].id);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].username) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].nickname) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].status) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].avatar) != 0) goto fail;
        int online = (users[i].id == s->bot_id) || rt_server_is_online(s, users[i].id);
        if (rt_pb_add_str(b, online ? "1" : "0") != 0) goto fail;
    }
    rt_db_free_users(users);
    return 0;
fail:
    rt_db_free_users(users);
    return -1;
}

void rt_server_send_user_list(rt_server_t *s, rt_client_t *c)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_user_list(s, &b) == 0) {
        rt_client_send(c, RT_S2C_USER_LIST, &b);
    }
    rt_pb_free(&b);
}

void rt_server_broadcast_user_list(rt_server_t *s)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_user_list(s, &b) != 0) {
        rt_pb_free(&b);
        return;
    }
    client_snapshot_t snap = snapshot_clients(s, 1);
    for (int i = 0; i < snap.count; ++i) {
        rt_client_send(snap.items[i], RT_S2C_USER_LIST, &b);
    }
    free_snapshot(&snap);
    rt_pb_free(&b);
}

static int build_room_list(rt_server_t *s, rt_client_t *c, rt_pb_t *b)
{
    rt_room_t *rooms = NULL;
    int n = 0;
    if (rt_db_list_rooms(&s->db, c->user_id, &rooms, &n) != 0) {
        return -1;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", n);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof(buf), "%d", rooms[i].id);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        if (rt_pb_add_str(b, rooms[i].name) != 0) goto fail;
        if (rt_pb_add_str(b, rooms[i].topic) != 0) goto fail;
        if (rt_pb_add_str(b, rooms[i].owner_name) != 0) goto fail;
        if (rt_pb_add_str(b, rooms[i].is_private ? "1" : "0") != 0) goto fail;
        if (rt_pb_add_str(b, rooms[i].is_member ? "1" : "0") != 0) goto fail;
        snprintf(buf, sizeof(buf), "%d", rooms[i].member_count);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        snprintf(buf, sizeof(buf), "%d", rooms[i].unread);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
    }
    rt_db_free_rooms(rooms);
    return 0;
fail:
    rt_db_free_rooms(rooms);
    return -1;
}

void rt_server_send_room_list(rt_server_t *s, rt_client_t *c)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_room_list(s, c, &b) == 0) {
        rt_client_send(c, RT_S2C_ROOM_LIST, &b);
    }
    rt_pb_free(&b);
}

void rt_server_broadcast_room_list_all(rt_server_t *s)
{
    client_snapshot_t snap = snapshot_clients(s, 1);
    for (int i = 0; i < snap.count; ++i) {
        rt_server_send_room_list(s, snap.items[i]);
    }
    free_snapshot(&snap);
}

static int build_room_users(rt_server_t *s, int room_id, rt_pb_t *b)
{
    rt_user_t *users = NULL;
    int n = 0;
    if (rt_db_room_users(&s->db, room_id, &users, &n) != 0) {
        return -1;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", room_id);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    snprintf(buf, sizeof(buf), "%d", n);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof(buf), "%d", users[i].id);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].username) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].nickname) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].status) != 0) goto fail;
        if (rt_pb_add_str(b, users[i].avatar) != 0) goto fail;
        int online = (users[i].id == s->bot_id) || rt_server_is_online(s, users[i].id);
        if (rt_pb_add_str(b, online ? "1" : "0") != 0) goto fail;
    }
    rt_db_free_users(users);
    return 0;
fail:
    rt_db_free_users(users);
    return -1;
}

void rt_server_send_room_users(rt_server_t *s, rt_client_t *c, int room_id)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_room_users(s, room_id, &b) == 0) {
        rt_client_send(c, RT_S2C_ROOM_USERS, &b);
    }
    rt_pb_free(&b);
}

void rt_server_broadcast_room_users(rt_server_t *s, int room_id)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_room_users(s, room_id, &b) != 0) {
        rt_pb_free(&b);
        return;
    }
    int *ids = NULL;
    int n = 0;
    if (rt_db_room_member_ids(&s->db, room_id, &ids, &n) == 0) {
        for (int i = 0; i < n; ++i) {
            rt_client_t *c = rt_server_find_client(s, ids[i]);
            if (c) {
                rt_client_send(c, RT_S2C_ROOM_USERS, &b);
                rt_client_unref(c);
            }
        }
    }
    free(ids);
    rt_pb_free(&b);
}

static int build_chat(rt_pb_t *b, const rt_message_t *m)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%lld", m->id);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    snprintf(buf, sizeof(buf), "%d", m->room_id);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    snprintf(buf, sizeof(buf), "%d", m->sender_id);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    if (rt_pb_add_str(b, m->sender_name) != 0) return -1;
    snprintf(buf, sizeof(buf), "%d", m->kind);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    snprintf(buf, sizeof(buf), "%lld", (long long)m->created_at);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    if (rt_pb_add_str(b, m->text) != 0) return -1;
    snprintf(buf, sizeof(buf), "%d", m->file_id);
    if (rt_pb_add_str(b, buf) != 0) return -1;
    return 0;
}

void rt_server_broadcast_chat_except(rt_server_t *s, int room_id,
                                     const rt_message_t *m, int except_user_id)
{
    if (!s || !m) return;
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_chat(&b, m) != 0) {
        rt_pb_free(&b);
        return;
    }
    int *ids = NULL;
    int n = 0;
    if (rt_db_room_member_ids(&s->db, room_id, &ids, &n) == 0) {
        for (int i = 0; i < n; ++i) {
            if (ids[i] == except_user_id) continue;
            rt_client_t *c = rt_server_find_client(s, ids[i]);
            if (c) {
                rt_client_send(c, RT_S2C_CHAT, &b);
                rt_client_unref(c);
            }
        }
    }
    free(ids);
    rt_pb_free(&b);
}

void rt_server_broadcast_chat(rt_server_t *s, int room_id, const rt_message_t *m)
{
    rt_server_broadcast_chat_except(s, room_id, m, 0);
}

void rt_server_send_history_page(rt_server_t *s, rt_client_t *c, int room_id,
                                 long long before_id, int limit)
{
    rt_message_t *msgs = NULL;
    int n = 0;
    if (rt_db_history(&s->db, room_id, before_id, limit, &msgs, &n) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "히스토리를 불러오지 못했습니다.");
        return;
    }
    rt_pb_t b;
    rt_pb_init(&b);
    char buf[64];
    snprintf(buf, sizeof(buf), "%d", room_id);
    if (rt_pb_add_str(&b, buf) != 0) goto done;
    snprintf(buf, sizeof(buf), "%d", n);
    if (rt_pb_add_str(&b, buf) != 0) goto done;
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof(buf), "%lld", msgs[i].id);
        if (rt_pb_add_str(&b, buf) != 0) goto done;
        snprintf(buf, sizeof(buf), "%d", msgs[i].sender_id);
        if (rt_pb_add_str(&b, buf) != 0) goto done;
        if (rt_pb_add_str(&b, msgs[i].sender_name) != 0) goto done;
        snprintf(buf, sizeof(buf), "%d", msgs[i].kind);
        if (rt_pb_add_str(&b, buf) != 0) goto done;
        snprintf(buf, sizeof(buf), "%lld", (long long)msgs[i].created_at);
        if (rt_pb_add_str(&b, buf) != 0) goto done;
        if (rt_pb_add_str(&b, msgs[i].text) != 0) goto done;
        snprintf(buf, sizeof(buf), "%d", msgs[i].file_id);
        if (rt_pb_add_str(&b, buf) != 0) goto done;
    }
    rt_client_send(c, RT_S2C_HISTORY, &b);
done:
    rt_pb_free(&b);
    rt_db_free_messages(msgs);
}

void rt_server_send_history(rt_server_t *s, rt_client_t *c, int room_id)
{
    rt_server_send_history_page(s, c, room_id, 0, 50);
}

static int build_file_list(rt_server_t *s, int room_id, rt_pb_t *b)
{
    rt_file_t *files = NULL;
    int n = 0;
    if (rt_db_list_files(&s->db, room_id, &files, &n) != 0) {
        return -1;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%d", room_id);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    snprintf(buf, sizeof(buf), "%d", n);
    if (rt_pb_add_str(b, buf) != 0) goto fail;
    for (int i = 0; i < n; ++i) {
        snprintf(buf, sizeof(buf), "%d", files[i].id);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        if (rt_pb_add_str(b, files[i].name) != 0) goto fail;
        snprintf(buf, sizeof(buf), "%llu", (unsigned long long)files[i].size);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
        if (rt_pb_add_str(b, files[i].sha256) != 0) goto fail;
        if (rt_pb_add_str(b, files[i].uploader_name) != 0) goto fail;
        snprintf(buf, sizeof(buf), "%lld", (long long)files[i].created_at);
        if (rt_pb_add_str(b, buf) != 0) goto fail;
    }
    rt_db_free_files(files);
    return 0;
fail:
    rt_db_free_files(files);
    return -1;
}

void rt_server_send_file_list(rt_server_t *s, rt_client_t *c, int room_id)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (build_file_list(s, room_id, &b) == 0) {
        rt_client_send(c, RT_S2C_FILE_LIST, &b);
    }
    rt_pb_free(&b);
}

void rt_server_broadcast_motd(rt_server_t *s)
{
    char motd[sizeof(s->motd)];
    pthread_mutex_lock(&s->motd_lock);
    rt_strlcpy(motd, s->motd, sizeof(motd));
    pthread_mutex_unlock(&s->motd_lock);

    const char *fields[1] = {motd};
    client_snapshot_t snap = snapshot_clients(s, 1);
    for (int i = 0; i < snap.count; ++i) {
        rt_client_send_fields(snap.items[i], RT_S2C_MOTD, fields, 1);
    }
    free_snapshot(&snap);
}

void rt_server_system_message(rt_server_t *s, int room_id, const char *fmt, ...)
{
    char text[RT_MAX_TEXT];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);

    long long msg_id = 0;
    if (rt_db_insert_message(&s->db, room_id, s->bot_id, RT_KIND_SYSTEM,
                             text, 0, &msg_id) != 0) {
        return;
    }
    rt_message_t m;
    memset(&m, 0, sizeof(m));
    m.id = msg_id;
    m.room_id = room_id;
    m.sender_id = s->bot_id;
    rt_strlcpy(m.sender_name, "RetroBot", sizeof(m.sender_name));
    m.kind = RT_KIND_SYSTEM;
    m.created_at = time(NULL);
    rt_strlcpy(m.text, text, sizeof(m.text));
    rt_server_broadcast_chat(s, room_id, &m);
}

void rt_server_request_shutdown(rt_server_t *s)
{
    if (!s) return;
    atomic_store(&s->running, 0);
    if (s->wake_pipe[1] >= 0) {
        char b = 'x';
        ssize_t n = write(s->wake_pipe[1], &b, 1);
        (void)n;
    }
}

int rt_server_init(rt_server_t *s, const rt_config_t *cfg,
                   char *err, size_t err_size)
{
    if (!s || !cfg) return -1;
    memset(s, 0, sizeof(*s));
    s->cfg = *cfg;
    s->listen_fd = -1;
    s->wake_pipe[0] = s->wake_pipe[1] = -1;
    atomic_init(&s->running, 1);
    s->started_at = time(NULL);
    pthread_mutex_init(&s->clients_lock, NULL);
    pthread_mutex_init(&s->motd_lock, NULL);
    pthread_mutex_init(&s->uploads_lock, NULL);
    pthread_mutex_init(&s->downloads_lock, NULL);

    if (rt_mkdir_p(cfg->files_dir, 0755) != 0) {
        snprintf(err, err_size, "파일 디렉터리를 만들 수 없습니다: %s", cfg->files_dir);
        goto fail;
    }
    ensure_parent_dir(cfg->db_path);
    ensure_parent_dir(cfg->log_path);

    if (rt_db_open(&s->db, cfg->db_path, err, err_size) != 0) {
        goto fail;
    }
    s->bot_id = rt_db_get_bot_id(&s->db);
    s->lobby_id = rt_db_get_lobby_id(&s->db);
    if (s->bot_id <= 0 || s->lobby_id <= 0) {
        snprintf(err, err_size, "DB 초기 사용자/로비를 찾을 수 없습니다.");
        goto fail;
    }

    pthread_mutex_lock(&s->motd_lock);
    if (rt_read_text_file(cfg->motd_path, s->motd, sizeof(s->motd)) < 0) {
        rt_strlcpy(s->motd,
                   "*** RetroTalk 95 ***\n"
                   "RetroNet에 오신 것을 환영합니다.\n"
                   "왼쪽에서 채팅방을 고르고, /help 로 RetroBot을 불러 보세요.",
                   sizeof(s->motd));
    }
    pthread_mutex_unlock(&s->motd_lock);

    rt_files_init(s);

    if (pipe(s->wake_pipe) != 0) {
        snprintf(err, err_size, "wake pipe 생성 실패: %s", strerror(errno));
        goto fail;
    }
    fcntl(s->wake_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(s->wake_pipe[1], F_SETFL, O_NONBLOCK);
    fcntl(s->wake_pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(s->wake_pipe[1], F_SETFD, FD_CLOEXEC);

    s->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->listen_fd < 0) {
        snprintf(err, err_size, "socket 생성 실패: %s", strerror(errno));
        goto fail;
    }
    int one = 1;
    setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)cfg->port);
    if (bind(s->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        snprintf(err, err_size, "bind 실패 (%d): %s", cfg->port, strerror(errno));
        goto fail;
    }
    if (listen(s->listen_fd, 64) != 0) {
        snprintf(err, err_size, "listen 실패: %s", strerror(errno));
        goto fail;
    }
    return 0;

fail:
    rt_files_destroy(s);
    if (s->listen_fd >= 0) {
        close(s->listen_fd);
        s->listen_fd = -1;
    }
    if (s->wake_pipe[0] >= 0) close(s->wake_pipe[0]);
    if (s->wake_pipe[1] >= 0) close(s->wake_pipe[1]);
    s->wake_pipe[0] = s->wake_pipe[1] = -1;
    if (s->db.db) {
        rt_db_close(&s->db);
    }
    pthread_mutex_destroy(&s->clients_lock);
    pthread_mutex_destroy(&s->motd_lock);
    pthread_mutex_destroy(&s->uploads_lock);
    pthread_mutex_destroy(&s->downloads_lock);
    return -1;
}

static void set_client_socket_options(int fd)
{
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));
    struct timeval rcv = { .tv_sec = 5, .tv_usec = 0 };
    struct timeval snd = { .tv_sec = 10, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcv, sizeof(rcv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &snd, sizeof(snd));
}

void *rt_client_thread(void *arg)
{
    rt_client_t *c = arg;
    rt_server_t *s = c->server;
    RT_INFO("client connected: %s", c->ip);

    while (atomic_load(&s->running) && !atomic_load(&c->closing)) {
        uint8_t type = 0;
        uint8_t *payload = NULL;
        uint32_t len = 0;
        int rc = rt_recv_frame(c->fd, &type, &payload, &len);
        if (rc == RT_RECV_TIMEOUT) {
            if (time(NULL) - c->last_active > RT_IDLE_TIMEOUT) {
                RT_INFO("client idle timeout: %s", c->ip);
                break;
            }
            continue;
        }
        if (rc != RT_RECV_OK) {
            break;
        }
        c->last_active = time(NULL);
        rt_session_handle(c, type, payload, len);
    }

    int was_logged = c->logged_in;
    char nickname[RT_MAX_NICKNAME];
    char username[RT_MAX_USERNAME];
    int user_id = c->user_id;
    rt_strlcpy(nickname, c->nickname, sizeof(nickname));
    rt_strlcpy(username, c->username, sizeof(username));

    atomic_store(&c->closing, 1);
    shutdown(c->fd, SHUT_RDWR);

    pthread_mutex_lock(&s->clients_lock);
    rt_client_t **pp = &s->clients;
    while (*pp && *pp != c) {
        pp = &(*pp)->next;
    }
    if (*pp) {
        *pp = c->next;
        s->client_count--;
    }
    pthread_mutex_unlock(&s->clients_lock);

    if (was_logged) {
        RT_INFO("client disconnected: %s (%s)", username, c->ip);
        rt_server_system_message(s, s->lobby_id, "%s님이 퇴장했습니다.", nickname);
        rt_files_cleanup_user(s, user_id);
        rt_server_broadcast_user_list(s);
    } else {
        RT_INFO("client disconnected before login: %s", c->ip);
    }

    rt_client_unref(c);
    return NULL;
}

int rt_server_run(rt_server_t *s)
{
    if (!s || s->listen_fd < 0) return -1;
    g_signal_server = s;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    pthread_t console_tid;
    if (pthread_create(&console_tid, NULL, rt_admin_console, s) == 0) {
        pthread_detach(console_tid);
    }

    RT_INFO("RetroTalk server listening on port %d", s->cfg.port);
    RT_INFO("DB=%s FILES=%s ADMIN=%s", s->cfg.db_path, s->cfg.files_dir,
            s->cfg.admin_user);

    while (atomic_load(&s->running)) {
        struct pollfd pfds[2];
        pfds[0].fd = s->listen_fd;
        pfds[0].events = POLLIN;
        pfds[0].revents = 0;
        pfds[1].fd = s->wake_pipe[0];
        pfds[1].events = POLLIN;
        pfds[1].revents = 0;

        int pr = poll(pfds, 2, 1000);
        if (pr < 0) {
            if (errno == EINTR) continue;
            RT_ERROR("poll 실패: %s", strerror(errno));
            break;
        }
        if (pr == 0) continue;
        if (pfds[1].revents & POLLIN) {
            break;
        }
        if (!(pfds[0].revents & POLLIN)) {
            continue;
        }

        struct sockaddr_in caddr;
        socklen_t clen = sizeof(caddr);
        int fd = accept(s->listen_fd, (struct sockaddr *)&caddr, &clen);
        if (fd < 0) {
            if (errno == EINTR) continue;
            if (!atomic_load(&s->running)) break;
            RT_WARN("accept 실패: %s", strerror(errno));
            continue;
        }

        int full = 0;
        pthread_mutex_lock(&s->clients_lock);
        full = (s->client_count >= s->cfg.max_clients);
        pthread_mutex_unlock(&s->clients_lock);
        if (full) {
            const char *f[2] = {"7", "서버가 가득 찼습니다. 잠시 후 다시 시도하세요."};
            rt_send_fields(fd, RT_S2C_ERROR, f, 2);
            close(fd);
            continue;
        }

        set_client_socket_options(fd);

        rt_client_t *c = calloc(1, sizeof(*c));
        if (!c) {
            close(fd);
            continue;
        }
        c->server = s;
        c->fd = fd;
        inet_ntop(AF_INET, &caddr.sin_addr, c->ip, sizeof(c->ip));
        pthread_mutex_init(&c->send_lock, NULL);
        atomic_init(&c->refcount, 1);
        atomic_init(&c->closing, 0);
        c->last_active = time(NULL);

        pthread_mutex_lock(&s->clients_lock);
        c->next = s->clients;
        s->clients = c;
        s->client_count++;
        pthread_mutex_unlock(&s->clients_lock);

        if (pthread_create(&c->thread, NULL, rt_client_thread, c) != 0) {
            RT_ERROR("client thread 생성 실패");
            pthread_mutex_lock(&s->clients_lock);
            rt_client_t **pp = &s->clients;
            while (*pp && *pp != c) pp = &(*pp)->next;
            if (*pp) {
                *pp = c->next;
                s->client_count--;
            }
            pthread_mutex_unlock(&s->clients_lock);
            close(fd);
            pthread_mutex_destroy(&c->send_lock);
            free(c);
            continue;
        }
        pthread_detach(c->thread);
    }

    RT_INFO("server shutting down...");
    const char *reason[1] = {"서버가 종료됩니다. 잠시 후 다시 접속해 주세요."};
    client_snapshot_t snap = snapshot_clients(s, 0);
    for (int i = 0; i < snap.count; ++i) {
        rt_client_send_fields(snap.items[i], RT_S2C_SERVER_SHUTDOWN, reason, 1);
        shutdown(snap.items[i]->fd, SHUT_RDWR);
    }
    free_snapshot(&snap);

    for (int i = 0; i < 60; ++i) {
        pthread_mutex_lock(&s->clients_lock);
        int left = s->client_count;
        pthread_mutex_unlock(&s->clients_lock);
        if (left == 0) break;
        usleep(50 * 1000);
    }

    if (s->listen_fd >= 0) {
        close(s->listen_fd);
        s->listen_fd = -1;
    }
    g_signal_server = NULL;
    RT_INFO("server stopped");
    return 0;
}

void rt_server_destroy(rt_server_t *s)
{
    if (!s) return;
    rt_files_destroy(s);
    if (s->listen_fd >= 0) {
        close(s->listen_fd);
        s->listen_fd = -1;
    }
    if (s->wake_pipe[0] >= 0) close(s->wake_pipe[0]);
    if (s->wake_pipe[1] >= 0) close(s->wake_pipe[1]);
    s->wake_pipe[0] = s->wake_pipe[1] = -1;
    if (s->db.db) {
        rt_db_close(&s->db);
    }
    pthread_mutex_destroy(&s->clients_lock);
    pthread_mutex_destroy(&s->motd_lock);
    pthread_mutex_destroy(&s->uploads_lock);
    pthread_mutex_destroy(&s->downloads_lock);
}
