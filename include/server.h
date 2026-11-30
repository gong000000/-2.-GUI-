/*
 * RetroTalk - server.h
 * 서버 설정, 클라이언트 세션, 브로드캐스트, 파일 전송 인터페이스.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_SERVER_H
#define RT_SERVER_H

#include "common.h"
#include "db.h"
#include "log.h"
#include "protocol.h"

#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>

typedef struct {
    int            port;
    char           db_path[PATH_MAX];
    char           files_dir[PATH_MAX];
    char           motd_path[PATH_MAX];
    char           log_path[PATH_MAX];
    char           admin_user[RT_MAX_USERNAME];
    int            max_clients;
    rt_log_level_t log_level;
} rt_config_t;

typedef struct rt_server rt_server_t;
typedef struct rt_client rt_client_t;

struct rt_client {
    rt_server_t    *server;
    int             fd;
    char            ip[INET_ADDRSTRLEN];
    pthread_t       thread;
    pthread_mutex_t send_lock;
    _Atomic int     refcount;
    _Atomic int     closing;
    int             logged_in;
    int             user_id;
    char            username[RT_MAX_USERNAME];
    char            nickname[RT_MAX_NICKNAME];
    int             role;
    time_t          last_active;
    time_t          last_nudge;
    rt_client_t    *next;
};

struct rt_server {
    rt_config_t      cfg;
    int              listen_fd;
    int              wake_pipe[2];
    _Atomic int      running;
    rt_db_t          db;
    pthread_mutex_t  clients_lock;
    rt_client_t     *clients;
    int              client_count;
    int              bot_id;
    int              lobby_id;
    time_t           started_at;
    char             motd[2048];
    pthread_mutex_t  motd_lock;

    pthread_mutex_t  uploads_lock;
    struct rt_upload *uploads;
    pthread_mutex_t  downloads_lock;
    struct rt_download *downloads;
};

/* config.c */
void rt_config_defaults(rt_config_t *cfg);
int  rt_config_load(rt_config_t *cfg, int argc, char **argv,
                    char *err, size_t err_size);
void rt_config_print_help(const char *prog);

/* server.c */
int  rt_server_init(rt_server_t *s, const rt_config_t *cfg,
                    char *err, size_t err_size);
int  rt_server_run(rt_server_t *s);
void rt_server_request_shutdown(rt_server_t *s);
void rt_server_destroy(rt_server_t *s);

rt_client_t *rt_client_ref(rt_client_t *c);
void         rt_client_unref(rt_client_t *c);
int          rt_client_send(rt_client_t *c, uint8_t type, const rt_pb_t *payload);
int          rt_client_send_fields(rt_client_t *c, uint8_t type,
                                   const char **fields, int count);
void         rt_client_send_error(rt_client_t *c, int code, const char *msg);
void         rt_client_send_ok(rt_client_t *c, uint8_t request_type, const char *msg);
rt_client_t *rt_server_find_client(rt_server_t *s, int user_id);
int          rt_server_is_online(rt_server_t *s, int user_id);
int          rt_server_count_online(rt_server_t *s);

void rt_server_broadcast_user_list(rt_server_t *s);
void rt_server_send_user_list(rt_server_t *s, rt_client_t *c);
void rt_server_send_room_list(rt_server_t *s, rt_client_t *c);
void rt_server_broadcast_room_list_all(rt_server_t *s);
void rt_server_broadcast_room_users(rt_server_t *s, int room_id);
void rt_server_send_room_users(rt_server_t *s, rt_client_t *c, int room_id);
void rt_server_broadcast_chat(rt_server_t *s, int room_id, const rt_message_t *m);
void rt_server_broadcast_chat_except(rt_server_t *s, int room_id,
                                     const rt_message_t *m, int except_user_id);
void rt_server_send_history(rt_server_t *s, rt_client_t *c, int room_id);
void rt_server_send_history_page(rt_server_t *s, rt_client_t *c, int room_id,
                                 long long before_id, int limit);
void rt_server_send_file_list(rt_server_t *s, rt_client_t *c, int room_id);
void rt_server_broadcast_motd(rt_server_t *s);
void rt_server_system_message(rt_server_t *s, int room_id, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* session.c */
void *rt_client_thread(void *arg);
void  rt_session_handle(rt_client_t *c, uint8_t type,
                        uint8_t *payload, uint32_t len);

/* files.c */
void rt_files_init(rt_server_t *s);
void rt_files_destroy(rt_server_t *s);
void rt_files_cleanup_user(rt_server_t *s, int user_id);
int  rt_files_cancel(rt_server_t *s, int user_id, uint32_t transfer_id);
void rt_files_upload_begin(rt_client_t *c, const rt_fields_t *f);
void rt_files_upload_chunk(rt_client_t *c, const uint8_t *payload, uint32_t len);
void rt_files_upload_end(rt_client_t *c, const rt_fields_t *f);
void rt_files_download_begin(rt_client_t *c, const rt_fields_t *f);

/* bot.c */
void rt_bot_handle_message(rt_server_t *s, rt_client_t *c, int room_id,
                           const char *text);

/* admin.c */
void *rt_admin_console(void *arg);
int  rt_admin_execute(rt_server_t *s, rt_client_t *c,
                      const char *command, const char *arg1, const char *arg2,
                      char *reply, size_t reply_size);

#endif /* RT_SERVER_H */
