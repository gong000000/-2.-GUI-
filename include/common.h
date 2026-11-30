/*
 * RetroTalk - 90년대 감성 GUI 메신저
 * common.h : 서버와 클라이언트가 공유하는 상수, 메시지 타입, 데이터 모델
 *
 * Copyright (c) 2026 류동엽, 강동우
 * SPDX-License-Identifier: MIT
 */
#ifndef RT_COMMON_H
#define RT_COMMON_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define RT_VERSION            "1.0.0"
#define RT_DEFAULT_PORT       9090
#define RT_MAX_FRAME          (1024 * 1024)          /* 1 MiB */
#define RT_FILE_CHUNK         (64 * 1024)            /* 64 KiB */
#define RT_MAX_USERNAME       32
#define RT_MAX_NICKNAME       48
#define RT_MAX_ROOM_NAME      48
#define RT_MAX_TOPIC          200
#define RT_MAX_STATUS         120
#define RT_MAX_AVATAR         8
#define RT_MAX_FILENAME       255
#define RT_MAX_TEXT           4096
#define RT_MAX_FIELDS         2048
#define RT_SHA256_HEX         65
#define RT_SALT_HEX           33
#define RT_MAX_CLIENTS        64
#define RT_MAX_FILE_SIZE      (100ULL * 1024ULL * 1024ULL)
#define RT_MAX_HISTORY        200
#define RT_IDLE_TIMEOUT       180                    /* seconds */
#define RT_NUDGE_COOLDOWN     10                     /* seconds */

/*
 * 프레임 타입.
 * 0x01 ~ 0x3F : client -> server
 * 0x80 ~ 0xBF : server -> client
 *
 * 모든 제어 프레임의 payload는 NUL로 구분된 UTF-8 문자열 필드의 연속이다.
 * 파일 청크만 예외적으로 [u32 transfer_id][u64 offset][u32 data_len][data]를 쓴다.
 */
typedef enum {
    RT_C2S_REGISTER          = 0x01,
    RT_C2S_LOGIN             = 0x02,
    RT_C2S_LOGOUT            = 0x03,
    RT_C2S_PING              = 0x04,
    RT_C2S_ROOM_LIST         = 0x05,
    RT_C2S_ROOM_CREATE       = 0x06,
    RT_C2S_ROOM_JOIN         = 0x07,
    RT_C2S_ROOM_LEAVE        = 0x08,
    RT_C2S_ROOM_USERS        = 0x09,
    RT_C2S_CHAT              = 0x0A,
    RT_C2S_TYPING            = 0x0B,
    RT_C2S_NUDGE             = 0x0C,
    RT_C2S_READ              = 0x0D,
    RT_C2S_HISTORY           = 0x0E,
    RT_C2S_PROFILE           = 0x0F,
    RT_C2S_DM                = 0x10,
    RT_C2S_FILE_LIST         = 0x11,
    RT_C2S_FILE_UPLOAD_BEGIN = 0x12,
    RT_C2S_FILE_UPLOAD_CHUNK = 0x13,
    RT_C2S_FILE_UPLOAD_END   = 0x14,
    RT_C2S_FILE_DOWNLOAD     = 0x15,
    RT_C2S_FILE_CANCEL       = 0x16,
    RT_C2S_ADMIN             = 0x17,

    RT_S2C_OK                = 0x80,
    RT_S2C_ERROR             = 0x81,
    RT_S2C_WELCOME           = 0x82,
    RT_S2C_ROOM_LIST         = 0x83,
    RT_S2C_ROOM_JOINED       = 0x84,
    RT_S2C_ROOM_USERS        = 0x85,
    RT_S2C_USER_LIST         = 0x86,
    RT_S2C_CHAT              = 0x87,
    RT_S2C_HISTORY           = 0x88,
    RT_S2C_TYPING            = 0x89,
    RT_S2C_NUDGE             = 0x8A,
    RT_S2C_READ_STATE        = 0x8B,
    RT_S2C_DM                = 0x8C,
    RT_S2C_FILE_LIST         = 0x8D,
    RT_S2C_FILE_READY        = 0x8E,
    RT_S2C_FILE_CHUNK        = 0x8F,
    RT_S2C_FILE_DONE         = 0x90,
    RT_S2C_FILE_PROGRESS     = 0x91,
    RT_S2C_MOTD              = 0x92,
    RT_S2C_PONG              = 0x93,
    RT_S2C_KICKED            = 0x94,
    RT_S2C_SERVER_SHUTDOWN   = 0x95,
    RT_S2C_FILE_UPLOAD_READY = 0x96
} rt_msg_type_t;

typedef enum {
    RT_OK             = 0,
    RT_ERR_AUTH       = 1,
    RT_ERR_NOT_FOUND  = 2,
    RT_ERR_PERMISSION = 3,
    RT_ERR_PROTOCOL   = 4,
    RT_ERR_FILE       = 5,
    RT_ERR_RATE       = 6,
    RT_ERR_SERVER     = 7,
    RT_ERR_DUPLICATE  = 8,
    RT_ERR_BANNED     = 9
} rt_err_t;

typedef enum {
    RT_KIND_CHAT   = 0,
    RT_KIND_SYSTEM = 1,
    RT_KIND_EMOTE  = 2,
    RT_KIND_FILE   = 3
} rt_kind_t;

typedef enum {
    RT_ROLE_USER  = 0,
    RT_ROLE_ADMIN = 1
} rt_role_t;

typedef struct {
    int    id;
    char   username[RT_MAX_USERNAME];
    char   nickname[RT_MAX_NICKNAME];
    char   avatar[RT_MAX_AVATAR];
    char   status[RT_MAX_STATUS];
    int    role;
    int    banned;
    int    online;
    time_t created_at;
    time_t last_seen;
} rt_user_t;

typedef struct {
    int    id;
    char   name[RT_MAX_ROOM_NAME];
    char   topic[RT_MAX_TOPIC];
    int    owner_id;
    char   owner_name[RT_MAX_NICKNAME];
    int    is_private;
    int    is_member;
    int    is_system;
    int    member_count;
    int    unread;
    time_t created_at;
} rt_room_t;

typedef struct {
    long long id;
    int       room_id;
    int       sender_id;
    char      sender_name[RT_MAX_NICKNAME];
    int       kind;
    int       file_id;
    time_t    created_at;
    char      text[RT_MAX_TEXT];
} rt_message_t;

typedef struct {
    int      id;
    int      room_id;
    int      uploader_id;
    char     uploader_name[RT_MAX_NICKNAME];
    char     name[RT_MAX_FILENAME];
    uint64_t size;
    char     sha256[RT_SHA256_HEX];
    char     path[PATH_MAX];
    time_t   created_at;
} rt_file_t;

#endif /* RT_COMMON_H */
