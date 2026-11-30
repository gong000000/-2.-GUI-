/*
 * RetroTalk - db.h
 * SQLite3 영속화 계층. 모든 함수는 스레드 안전하다.
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_DB_H
#define RT_DB_H

#include "common.h"

#include <pthread.h>
#include <sqlite3.h>

typedef struct {
    sqlite3       *db;
    pthread_mutex_t lock;
} rt_db_t;

int  rt_db_open(rt_db_t *db, const char *path, char *err, size_t err_size);
void rt_db_close(rt_db_t *db);

int  rt_db_register(rt_db_t *db, const char *username, const char *password,
                    const char *nickname, rt_user_t *out,
                    char *err, size_t err_size);
int  rt_db_login(rt_db_t *db, const char *username, const char *password,
                 rt_user_t *out, char *err, size_t err_size);
int  rt_db_get_user(rt_db_t *db, int user_id, rt_user_t *out);
int  rt_db_get_user_by_name(rt_db_t *db, const char *username, rt_user_t *out);
int  rt_db_update_profile(rt_db_t *db, int user_id, const char *nickname,
                          const char *status, const char *avatar,
                          char *err, size_t err_size);
int  rt_db_list_users(rt_db_t *db, rt_user_t **out, int *count);
void rt_db_free_users(rt_user_t *users);

int  rt_db_list_rooms(rt_db_t *db, int user_id, rt_room_t **out, int *count);
void rt_db_free_rooms(rt_room_t *rooms);
int  rt_db_create_room(rt_db_t *db, const char *name, const char *topic,
                       int owner_id, int is_private, const char *password,
                       int *room_id, char *err, size_t err_size);
int  rt_db_join_room(rt_db_t *db, int room_id, int user_id,
                     const char *password, char *err, size_t err_size);
int  rt_db_leave_room(rt_db_t *db, int room_id, int user_id);
int  rt_db_is_member(rt_db_t *db, int room_id, int user_id);
int  rt_db_get_room(rt_db_t *db, int room_id, int user_id, rt_room_t *out);
int  rt_db_room_users(rt_db_t *db, int room_id, rt_user_t **out, int *count);
int  rt_db_room_member_ids(rt_db_t *db, int room_id, int **ids, int *count);
int  rt_db_unread_count(rt_db_t *db, int room_id, int user_id);

int  rt_db_insert_message(rt_db_t *db, int room_id, int sender_id, int kind,
                          const char *text, int file_id, long long *msg_id);
int  rt_db_history(rt_db_t *db, int room_id, long long before_id, int limit,
                   rt_message_t **out, int *count);
void rt_db_free_messages(rt_message_t *msgs);
int  rt_db_mark_read(rt_db_t *db, int room_id, int user_id, long long msg_id);

int  rt_db_add_file(rt_db_t *db, int room_id, int uploader_id,
                    const char *name, uint64_t size, const char *sha256,
                    const char *path, int *file_id);
int  rt_db_list_files(rt_db_t *db, int room_id, rt_file_t **out, int *count);
void rt_db_free_files(rt_file_t *files);
int  rt_db_get_file(rt_db_t *db, int file_id, rt_file_t *out);

int  rt_db_set_ban(rt_db_t *db, int user_id, int banned);
int  rt_db_set_role(rt_db_t *db, int user_id, int role);
int  rt_db_count_users(rt_db_t *db);
int  rt_db_count_rooms(rt_db_t *db);
int  rt_db_get_bot_id(rt_db_t *db);
int  rt_db_get_lobby_id(rt_db_t *db);

#endif /* RT_DB_H */
