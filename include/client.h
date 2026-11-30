/*
 * RetroTalk - client.h
 * GTK4 클라이언트 애플리케이션 구조와 네트워크/UI 인터페이스.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_CLIENT_H
#define RT_CLIENT_H

#include "common.h"
#include "crypto.h"
#include "protocol.h"

#include <gtk/gtk.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>

typedef struct rt_app rt_app_t;
typedef struct rt_transfer rt_transfer_t;

struct rt_transfer {
    rt_app_t      *app;
    uint32_t       id;
    int            is_upload;
    int            active;
    int            paused;
    int            complete;
    int            failed;
    _Atomic int    cancel;
    char           name[RT_MAX_FILENAME];
    char           path[PATH_MAX];       /* 업로드 원본 또는 다운로드 최종 경로 */
    char           part_path[PATH_MAX];  /* 다운로드 중 *.part */
    uint64_t       total;
    uint64_t       done;
    uint64_t       offset;               /* 다운로드 시작 오프셋 */
    int            room_id;
    int            file_id;
    char           sha256[RT_SHA256_HEX];
    FILE          *fp;
    GtkWidget     *row;
    GtkWidget     *progress;
    GtkWidget     *label;
    GtkWidget     *action;
    gint64         last_update;
    pthread_mutex_t lock;
};

typedef enum {
    RT_NET_CONNECTED,
    RT_NET_CONNECT_FAILED,
    RT_NET_DISCONNECTED,
    RT_NET_FRAME,
    RT_NET_TRANSFER_UPDATE
} rt_net_event_kind_t;

typedef struct {
    rt_net_event_kind_t kind;
    rt_app_t           *app;
    uint8_t             type;
    uint8_t            *payload;
    uint32_t            len;
    uint32_t            transfer_id;
    uint64_t            done;
    uint64_t            total;
    int                 state;   /* 0 진행, 1 완료, 2 실패, 3 취소 */
    char                message[256];
} rt_net_event_t;

typedef struct {
    rt_app_t *app;
    char      host[128];
    int       port;
    int       is_register;
    char      username[RT_MAX_USERNAME];
    char      password[65];
    char      nickname[RT_MAX_NICKNAME];
} rt_auth_req_t;

struct rt_app {
    GtkApplication *application;
    GtkWidget      *window;
    GtkWidget      *header;
    GtkWidget      *header_title;
    GtkWidget      *stack;
    GtkWidget      *status_label;
    GtkWidget      *clock_label;

    /* login */
    GtkWidget *login_page;
    GtkWidget *login_stack;
    GtkWidget *login_status;
    GtkWidget *login_spinner;
    GtkWidget *login_user;
    GtkWidget *login_pass;
    GtkWidget *login_server;
    GtkWidget *login_port;
    GtkWidget *login_button;
    GtkWidget *login_register_button;
    GtkWidget *reg_user;
    GtkWidget *reg_pass;
    GtkWidget *reg_pass2;
    GtkWidget *reg_nick;
    GtkWidget *reg_button;
    GtkWidget *reg_back_button;

    /* main */
    GtkWidget *chat_page;
    GtkWidget *sidebar;
    GtkWidget *profile_avatar;
    GtkWidget *profile_nick;
    GtkWidget *profile_status;
    GtkWidget *room_list;
    GtkWidget *user_list;
    GtkWidget *room_title;
    GtkWidget *room_topic;
    GtkWidget *room_count;
    GtkWidget *read_label;
    GtkWidget *chat_box;
    GtkWidget *chat_view;
    GtkTextBuffer *chat_buffer;
    GtkTextTag *tag_time, *tag_nick, *tag_text, *tag_system;
    GtkTextTag *tag_dm, *tag_file, *tag_emote;
    GtkWidget *input;
    GtkWidget *typing_label;
    GtkWidget *transfer_list;
    GtkWidget *transfer_expander;
    GtkWidget *file_dialog;
    GtkWidget *file_list;
    GtkWidget *file_dialog_title;
    GtkWidget *file_status;
    GtkWidget *members_dialog;
    GtkWidget *members_list;

    int   fd;
    pthread_mutex_t send_lock;
    pthread_t reader;
    pthread_t connector;
    _Atomic int connected;
    _Atomic int connecting;
    _Atomic int quitting;

    char server[128];
    int  port;
    char username[RT_MAX_USERNAME];
    char nickname[RT_MAX_NICKNAME];
    char avatar[RT_MAX_AVATAR];
    char status[RT_MAX_STATUS];
    int  user_id;
    int  role;

    int  current_room;
    char current_room_name[RT_MAX_ROOM_NAME];
    char current_room_topic[RT_MAX_TOPIC];
    int  current_room_members;
    long long last_message_id;

    GList *rooms;      /* rt_room_t* */
    GList *users;      /* rt_user_t* */
    GList *room_users; /* rt_user_t* */
    GList *files;      /* rt_file_t* */
    GHashTable *transfers; /* GUINT_TO_POINTER(id) -> rt_transfer_t* */

    char motd[2048];
    char theme[16];
    int  sound;
    gint64 last_typing;
    gint64 typing_until;
    gint64 last_ping;
};

/* app lifecycle */
void rt_app_init(rt_app_t *app);
void rt_app_shutdown(rt_app_t *app);

/* net.c */
void rt_net_connect_async(rt_app_t *app, rt_auth_req_t *req);
int  rt_client_send_frame(rt_app_t *app, uint8_t type, const rt_pb_t *payload);
int  rt_client_send_fields(rt_app_t *app, uint8_t type,
                           const char **fields, int count);
int  rt_client_send_file_chunk(rt_app_t *app, uint8_t type,
                               uint32_t transfer_id, uint64_t offset,
                               const void *data, uint32_t data_len);
void rt_client_disconnect(rt_app_t *app);

/* ui.c */
GtkWidget *rt_ui_build(rt_app_t *app);
gboolean rt_net_event_cb(gpointer data);
void rt_ui_set_status(rt_app_t *app, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void rt_ui_set_login_busy(rt_app_t *app, int busy, const char *status);
void rt_ui_show_message(rt_app_t *app, const char *title, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void rt_ui_show_error(rt_app_t *app, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void rt_ui_back_to_login(rt_app_t *app, const char *reason);
void rt_ui_flash_nudge(rt_app_t *app);

/* ui_chat.c */
void rt_ui_handle_frame(rt_app_t *app, uint8_t type,
                        uint8_t *payload, uint32_t len);
void rt_ui_rebuild_rooms(rt_app_t *app);
void rt_ui_rebuild_users(rt_app_t *app);
void rt_ui_enter_room(rt_app_t *app, const rt_room_t *room);
void rt_ui_chat_clear(rt_app_t *app);
void rt_ui_chat_append(rt_app_t *app, const char *sender, const char *text,
                       int kind, time_t when, int file_id, int is_dm,
                       const char *target);

/* ui_files.c */
void rt_files_ui_init(rt_app_t *app);
void rt_files_handle_frame(rt_app_t *app, uint8_t type,
                           uint8_t *payload, uint32_t len);
void rt_files_start_upload(rt_app_t *app, const char *path);
void rt_files_show_dialog(rt_app_t *app);
void rt_files_update_transfer(rt_app_t *app, uint32_t id,
                              uint64_t done, uint64_t total, int state,
                              const char *message);
void rt_files_clear_room(rt_app_t *app);
void rt_files_free_all(rt_app_t *app);

/* ui_dialogs.c */
void rt_ui_show_motd(rt_app_t *app);
void rt_ui_show_about(rt_app_t *app);
void rt_ui_show_profile(rt_app_t *app);
void rt_ui_show_create_room(rt_app_t *app);
void rt_ui_ask_room_password(rt_app_t *app, int room_id, const char *name);
void rt_ui_show_members(rt_app_t *app);
void rt_ui_rebuild_members(rt_app_t *app);
GtkWidget *rt_ui_emoticon_popover(GtkWidget *entry);
void rt_ui_insert_emoticon(GtkWidget *entry, const char *symbol);

/* theme.c / settings.c */
void rt_settings_load(rt_app_t *app);
void rt_settings_save(rt_app_t *app);
void rt_theme_load(rt_app_t *app);
void rt_theme_apply(rt_app_t *app, const char *name);
void rt_theme_cycle(rt_app_t *app);

/* emoticons.c */
char *rt_emoticon_expand(const char *text);

#endif /* RT_CLIENT_H */
