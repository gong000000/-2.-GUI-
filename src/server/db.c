/*
 * RetroTalk - db.c
 * SQLite3 기반 사용자/채팅방/메시지/파일 저장소.
 */
#include "db.h"

#include "crypto.h"
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define USER_COLS \
    "u.id,u.username,u.password_hash,u.salt,u.nickname,u.avatar," \
    "u.status,u.role,u.banned,u.created_at,u.last_seen"

static void set_err(char *err, size_t err_size, const char *fmt, ...)
{
    if (!err || err_size == 0) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, err_size, fmt, ap);
    va_end(ap);
}

static int exec_sql(sqlite3 *db, const char *sql, char *err, size_t err_size)
{
    char *msg = NULL;
    int rc = sqlite3_exec(db, sql, NULL, NULL, &msg);
    if (rc != SQLITE_OK) {
        set_err(err, err_size, "DB 오류: %s", msg ? msg : sqlite3_errmsg(db));
        sqlite3_free(msg);
        return -1;
    }
    return 0;
}

static void user_from_stmt(sqlite3_stmt *st, rt_user_t *out,
                           char *hash, size_t hash_size,
                           char *salt, size_t salt_size)
{
    memset(out, 0, sizeof(*out));
    out->id = sqlite3_column_int(st, 0);
    rt_strlcpy(out->username, (const char *)sqlite3_column_text(st, 1),
               sizeof(out->username));
    if (hash && hash_size) {
        rt_strlcpy(hash, (const char *)sqlite3_column_text(st, 2), hash_size);
    }
    if (salt && salt_size) {
        rt_strlcpy(salt, (const char *)sqlite3_column_text(st, 3), salt_size);
    }
    rt_strlcpy(out->nickname, (const char *)sqlite3_column_text(st, 4),
               sizeof(out->nickname));
    rt_strlcpy(out->avatar, (const char *)sqlite3_column_text(st, 5),
               sizeof(out->avatar));
    rt_strlcpy(out->status, (const char *)sqlite3_column_text(st, 6),
               sizeof(out->status));
    out->role = sqlite3_column_int(st, 7);
    out->banned = sqlite3_column_int(st, 8);
    out->created_at = (time_t)sqlite3_column_int64(st, 9);
    out->last_seen = (time_t)sqlite3_column_int64(st, 10);
    out->online = 0;
}

static int get_user_locked(rt_db_t *db, int user_id, rt_user_t *out)
{
    sqlite3_stmt *st = NULL;
    char sql[512];
    snprintf(sql, sizeof(sql), "SELECT " USER_COLS " FROM users u WHERE u.id=?");
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(st, 1, user_id);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        user_from_stmt(st, out, NULL, 0, NULL, 0);
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

static int get_user_by_name_locked(rt_db_t *db, const char *username, rt_user_t *out)
{
    sqlite3_stmt *st = NULL;
    char sql[512];
    snprintf(sql, sizeof(sql), "SELECT " USER_COLS " FROM users u WHERE u.username=?");
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(st, 1, username, -1, SQLITE_TRANSIENT);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        user_from_stmt(st, out, NULL, 0, NULL, 0);
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

static int grow(void **arr, int *cap, size_t elem)
{
    if (*cap == 0) {
        *cap = 8;
        *arr = calloc((size_t)*cap, elem);
        return *arr ? 0 : -1;
    }
    int next = *cap * 2;
    void *p = realloc(*arr, (size_t)next * elem);
    if (!p) {
        return -1;
    }
    *arr = p;
    *cap = next;
    return 0;
}

int rt_db_open(rt_db_t *db, const char *path, char *err, size_t err_size)
{
    if (!db || !path) {
        return -1;
    }
    memset(db, 0, sizeof(*db));
    pthread_mutex_init(&db->lock, NULL);

    int rc = sqlite3_open_v2(path, &db->db,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                             SQLITE_OPEN_FULLMUTEX, NULL);
    if (rc != SQLITE_OK) {
        set_err(err, err_size, "DB를 열 수 없습니다: %s",
                db->db ? sqlite3_errmsg(db->db) : "unknown");
        if (db->db) {
            sqlite3_close(db->db);
            db->db = NULL;
        }
        pthread_mutex_destroy(&db->lock);
        return -1;
    }
    sqlite3_busy_timeout(db->db, 5000);

    const char *schema =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA foreign_keys=ON;"
        "CREATE TABLE IF NOT EXISTS users ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " username TEXT NOT NULL UNIQUE,"
        " password_hash TEXT NOT NULL,"
        " salt TEXT NOT NULL,"
        " nickname TEXT NOT NULL,"
        " avatar TEXT NOT NULL DEFAULT '☺',"
        " status TEXT NOT NULL DEFAULT '온라인',"
        " role INTEGER NOT NULL DEFAULT 0,"
        " banned INTEGER NOT NULL DEFAULT 0,"
        " created_at INTEGER NOT NULL,"
        " last_seen INTEGER NOT NULL DEFAULT 0"
        ");"
        "CREATE TABLE IF NOT EXISTS rooms ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " name TEXT NOT NULL UNIQUE,"
        " topic TEXT NOT NULL DEFAULT '',"
        " owner_id INTEGER,"
        " is_private INTEGER NOT NULL DEFAULT 0,"
        " password_hash TEXT,"
        " password_salt TEXT,"
        " is_system INTEGER NOT NULL DEFAULT 0,"
        " created_at INTEGER NOT NULL,"
        " FOREIGN KEY(owner_id) REFERENCES users(id) ON DELETE SET NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS room_members ("
        " room_id INTEGER NOT NULL,"
        " user_id INTEGER NOT NULL,"
        " joined_at INTEGER NOT NULL,"
        " last_read_id INTEGER NOT NULL DEFAULT 0,"
        " PRIMARY KEY(room_id,user_id),"
        " FOREIGN KEY(room_id) REFERENCES rooms(id) ON DELETE CASCADE,"
        " FOREIGN KEY(user_id) REFERENCES users(id) ON DELETE CASCADE"
        ");"
        "CREATE TABLE IF NOT EXISTS files ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " room_id INTEGER NOT NULL,"
        " uploader_id INTEGER,"
        " name TEXT NOT NULL,"
        " size INTEGER NOT NULL,"
        " sha256 TEXT NOT NULL,"
        " stored_path TEXT NOT NULL,"
        " created_at INTEGER NOT NULL,"
        " FOREIGN KEY(room_id) REFERENCES rooms(id) ON DELETE CASCADE,"
        " FOREIGN KEY(uploader_id) REFERENCES users(id) ON DELETE SET NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS messages ("
        " id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " room_id INTEGER NOT NULL,"
        " sender_id INTEGER,"
        " kind INTEGER NOT NULL DEFAULT 0,"
        " content TEXT NOT NULL,"
        " file_id INTEGER,"
        " created_at INTEGER NOT NULL,"
        " FOREIGN KEY(room_id) REFERENCES rooms(id) ON DELETE CASCADE,"
        " FOREIGN KEY(sender_id) REFERENCES users(id) ON DELETE SET NULL,"
        " FOREIGN KEY(file_id) REFERENCES files(id) ON DELETE SET NULL"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_messages_room_id ON messages(room_id,id);"
        "CREATE INDEX IF NOT EXISTS idx_files_room_id ON files(room_id,id);"
        "CREATE INDEX IF NOT EXISTS idx_members_user ON room_members(user_id);"
        "INSERT OR IGNORE INTO users"
        " (username,password_hash,salt,nickname,avatar,status,role,created_at,last_seen)"
        " VALUES ('retrobot','!','!','RetroBot','☎','RetroNet 안내봇',0,"
        " strftime('%s','now'),0);"
        "INSERT OR IGNORE INTO rooms (name,topic,owner_id,is_private,is_system,created_at)"
        " VALUES ('lobby','90년대 감성 채팅의 시작',"
        " (SELECT id FROM users WHERE username='retrobot'),0,1,strftime('%s','now'));"
        "INSERT OR IGNORE INTO room_members (room_id,user_id,joined_at,last_read_id)"
        " SELECT r.id,u.id,strftime('%s','now'),0 FROM rooms r, users u"
        " WHERE r.name='lobby' AND u.username='retrobot';";

    if (exec_sql(db->db, schema, err, err_size) != 0) {
        sqlite3_close(db->db);
        db->db = NULL;
        pthread_mutex_destroy(&db->lock);
        return -1;
    }
    return 0;
}

void rt_db_close(rt_db_t *db)
{
    if (!db) {
        return;
    }
    pthread_mutex_lock(&db->lock);
    if (db->db) {
        sqlite3_close(db->db);
        db->db = NULL;
    }
    pthread_mutex_unlock(&db->lock);
    pthread_mutex_destroy(&db->lock);
}

int rt_db_register(rt_db_t *db, const char *username, const char *password,
                   const char *nickname, rt_user_t *out,
                   char *err, size_t err_size)
{
    if (!db || !username || !password || !nickname || !out) {
        return -1;
    }
    if (!rt_validate_username(username)) {
        set_err(err, err_size, "아이디는 영문으로 시작하는 3~31자의 영문/숫자/_/- 이어야 합니다.");
        return -1;
    }
    if (!rt_validate_password(password)) {
        set_err(err, err_size, "비밀번호는 4~64자이어야 합니다.");
        return -1;
    }
    if (!rt_validate_nickname(nickname)) {
        set_err(err, err_size, "닉네임은 1~47자이어야 합니다.");
        return -1;
    }

    char salt[RT_SALT_HEX];
    char hash[RT_SHA256_HEX];
    if (rt_password_create(password, salt, hash) != 0) {
        set_err(err, err_size, "비밀번호 해시 생성에 실패했습니다.");
        return -1;
    }

    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db, "SELECT 1 FROM users WHERE username=?",
                           -1, &st, NULL) != SQLITE_OK) {
        set_err(err, err_size, "DB 오류: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_text(st, 1, username, -1, SQLITE_TRANSIENT);
    int exists = (sqlite3_step(st) == SQLITE_ROW);
    sqlite3_finalize(st);
    if (exists) {
        set_err(err, err_size, "이미 사용 중인 아이디입니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }

    if (sqlite3_prepare_v2(db->db,
            "INSERT INTO users"
            " (username,password_hash,salt,nickname,avatar,status,role,created_at,last_seen)"
            " VALUES (?,?,?,?,?,?,0,?,0)",
            -1, &st, NULL) != SQLITE_OK) {
        set_err(err, err_size, "DB 오류: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    time_t now = time(NULL);
    sqlite3_bind_text(st, 1, username, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, hash, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, salt, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, nickname, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, "☺", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 6, "온라인", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 7, (sqlite3_int64)now);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_err(err, err_size, "회원가입에 실패했습니다: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }

    int user_id = (int)sqlite3_last_insert_rowid(db->db);
    sqlite3_prepare_v2(db->db,
        "INSERT OR IGNORE INTO room_members (room_id,user_id,joined_at,last_read_id)"
        " SELECT id,?,?,0 FROM rooms WHERE name='lobby'",
        -1, &st, NULL);
    sqlite3_bind_int(st, 1, user_id);
    sqlite3_bind_int64(st, 2, (sqlite3_int64)now);
    sqlite3_step(st);
    sqlite3_finalize(st);

    if (get_user_locked(db, user_id, out) != 0) {
        set_err(err, err_size, "가입 후 사용자 조회에 실패했습니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    pthread_mutex_unlock(&db->lock);
    return 0;
}

int rt_db_login(rt_db_t *db, const char *username, const char *password,
                rt_user_t *out, char *err, size_t err_size)
{
    if (!db || !username || !password || !out) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    char sql[512];
    snprintf(sql, sizeof(sql), "SELECT " USER_COLS " FROM users u WHERE u.username=?");
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        set_err(err, err_size, "DB 오류: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_text(st, 1, username, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        set_err(err, err_size, "아이디 또는 비밀번호가 올바르지 않습니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    char hash[RT_SHA256_HEX], salt[RT_SALT_HEX];
    user_from_stmt(st, out, hash, sizeof(hash), salt, sizeof(salt));
    sqlite3_finalize(st);

    if (out->banned) {
        set_err(err, err_size, "차단된 계정입니다. 관리자에게 문의하세요.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    if (!rt_password_verify(password, salt, hash)) {
        set_err(err, err_size, "아이디 또는 비밀번호가 올바르지 않습니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }

    time_t now = time(NULL);
    sqlite3_prepare_v2(db->db, "UPDATE users SET last_seen=? WHERE id=?", -1, &st, NULL);
    sqlite3_bind_int64(st, 1, (sqlite3_int64)now);
    sqlite3_bind_int(st, 2, out->id);
    sqlite3_step(st);
    sqlite3_finalize(st);

    sqlite3_prepare_v2(db->db,
        "INSERT OR IGNORE INTO room_members (room_id,user_id,joined_at,last_read_id)"
        " SELECT id,?,?,0 FROM rooms WHERE name='lobby'",
        -1, &st, NULL);
    sqlite3_bind_int(st, 1, out->id);
    sqlite3_bind_int64(st, 2, (sqlite3_int64)now);
    sqlite3_step(st);
    sqlite3_finalize(st);

    out->last_seen = now;
    pthread_mutex_unlock(&db->lock);
    return 0;
}

int rt_db_get_user(rt_db_t *db, int user_id, rt_user_t *out)
{
    if (!db || !out) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    int rc = get_user_locked(db, user_id, out);
    pthread_mutex_unlock(&db->lock);
    return rc;
}

int rt_db_get_user_by_name(rt_db_t *db, const char *username, rt_user_t *out)
{
    if (!db || !username || !out) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    int rc = get_user_by_name_locked(db, username, out);
    pthread_mutex_unlock(&db->lock);
    return rc;
}

int rt_db_update_profile(rt_db_t *db, int user_id, const char *nickname,
                         const char *status, const char *avatar,
                         char *err, size_t err_size)
{
    if (!db || !nickname || !status || !avatar) {
        return -1;
    }
    if (!rt_validate_nickname(nickname)) {
        set_err(err, err_size, "닉네임이 올바르지 않습니다.");
        return -1;
    }
    if (strlen(status) >= RT_MAX_STATUS) {
        set_err(err, err_size, "상태 메시지가 너무 깁니다.");
        return -1;
    }
    if (strlen(avatar) >= RT_MAX_AVATAR) {
        set_err(err, err_size, "아바타가 너무 깁니다.");
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db,
            "UPDATE users SET nickname=?,status=?,avatar=? WHERE id=?",
            -1, &st, NULL) != SQLITE_OK) {
        set_err(err, err_size, "DB 오류: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_text(st, 1, nickname, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, status, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, avatar, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 4, user_id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    if (rc != SQLITE_DONE) {
        set_err(err, err_size, "프로필 저장에 실패했습니다.");
        return -1;
    }
    return 0;
}

int rt_db_list_users(rt_db_t *db, rt_user_t **out, int *count)
{
    if (!db || !out || !count) {
        return -1;
    }
    *out = NULL;
    *count = 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    char sql[512];
    snprintf(sql, sizeof(sql), "SELECT " USER_COLS " FROM users u ORDER BY u.id");
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    int cap = 0;
    rt_user_t *arr = NULL;
    int n = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap && grow((void **)&arr, &cap, sizeof(*arr)) != 0) {
            free(arr);
            sqlite3_finalize(st);
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
        user_from_stmt(st, &arr[n], NULL, 0, NULL, 0);
        ++n;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    *out = arr;
    *count = n;
    return 0;
}

void rt_db_free_users(rt_user_t *users)
{
    free(users);
}

int rt_db_list_rooms(rt_db_t *db, int user_id, rt_room_t **out, int *count)
{
    if (!db || !out || !count) {
        return -1;
    }
    *out = NULL;
    *count = 0;
    pthread_mutex_lock(&db->lock);
    const char *sql =
        "SELECT r.id,r.name,r.topic,r.owner_id,COALESCE(u.nickname,'system'),"
        " r.is_private,r.is_system,"
        " EXISTS(SELECT 1 FROM room_members m WHERE m.room_id=r.id AND m.user_id=?1),"
        " (SELECT COUNT(*) FROM room_members m2 WHERE m2.room_id=r.id),"
        " CASE WHEN EXISTS(SELECT 1 FROM room_members m3"
        "                  WHERE m3.room_id=r.id AND m3.user_id=?1)"
        "      THEN (SELECT COUNT(*) FROM messages msg"
        "            WHERE msg.room_id=r.id AND msg.id >"
        "              COALESCE((SELECT last_read_id FROM room_members m4"
        "                        WHERE m4.room_id=r.id AND m4.user_id=?1),0))"
        "      ELSE 0 END"
        " FROM rooms r LEFT JOIN users u ON u.id=r.owner_id"
        " ORDER BY r.is_system DESC, r.id ASC";
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, user_id);
    int cap = 0, n = 0;
    rt_room_t *arr = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap && grow((void **)&arr, &cap, sizeof(*arr)) != 0) {
            free(arr);
            sqlite3_finalize(st);
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
        rt_room_t *r = &arr[n];
        memset(r, 0, sizeof(*r));
        r->id = sqlite3_column_int(st, 0);
        rt_strlcpy(r->name, (const char *)sqlite3_column_text(st, 1), sizeof(r->name));
        rt_strlcpy(r->topic, (const char *)sqlite3_column_text(st, 2), sizeof(r->topic));
        r->owner_id = sqlite3_column_int(st, 3);
        rt_strlcpy(r->owner_name, (const char *)sqlite3_column_text(st, 4),
                   sizeof(r->owner_name));
        r->is_private = sqlite3_column_int(st, 5);
        r->is_system = sqlite3_column_int(st, 6);
        r->is_member = sqlite3_column_int(st, 7);
        r->member_count = sqlite3_column_int(st, 8);
        r->unread = sqlite3_column_int(st, 9);
        ++n;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    *out = arr;
    *count = n;
    return 0;
}

void rt_db_free_rooms(rt_room_t *rooms)
{
    free(rooms);
}

int rt_db_create_room(rt_db_t *db, const char *name, const char *topic,
                      int owner_id, int is_private, const char *password,
                      int *room_id, char *err, size_t err_size)
{
    if (!db || !name || !room_id) {
        return -1;
    }
    if (!rt_validate_room_name(name)) {
        set_err(err, err_size, "방 이름은 1~47자이며 / \\ 를 포함할 수 없습니다.");
        return -1;
    }
    if (is_private && (!password || strlen(password) < 4)) {
        set_err(err, err_size, "비공개방은 4자 이상의 비밀번호가 필요합니다.");
        return -1;
    }
    char salt[RT_SALT_HEX] = {0};
    char hash[RT_SHA256_HEX] = {0};
    if (is_private && rt_password_create(password, salt, hash) != 0) {
        set_err(err, err_size, "방 비밀번호 처리에 실패했습니다.");
        return -1;
    }

    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db, "SELECT 1 FROM rooms WHERE name=?",
                           -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    int exists = (sqlite3_step(st) == SQLITE_ROW);
    sqlite3_finalize(st);
    if (exists) {
        set_err(err, err_size, "이미 같은 이름의 방이 있습니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }

    if (sqlite3_prepare_v2(db->db,
            "INSERT INTO rooms"
            " (name,topic,owner_id,is_private,password_hash,password_salt,is_system,created_at)"
            " VALUES (?,?,?,?,?,?,0,?)",
            -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    time_t now = time(NULL);
    sqlite3_bind_text(st, 1, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, topic ? topic : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, owner_id);
    sqlite3_bind_int(st, 4, is_private ? 1 : 0);
    if (is_private) {
        sqlite3_bind_text(st, 5, hash, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 6, salt, -1, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(st, 5);
        sqlite3_bind_null(st, 6);
    }
    sqlite3_bind_int64(st, 7, (sqlite3_int64)now);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_err(err, err_size, "방 생성에 실패했습니다: %s", sqlite3_errmsg(db->db));
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    int id = (int)sqlite3_last_insert_rowid(db->db);

    sqlite3_prepare_v2(db->db,
        "INSERT OR IGNORE INTO room_members (room_id,user_id,joined_at,last_read_id)"
        " VALUES (?,?,?,0)", -1, &st, NULL);
    sqlite3_bind_int(st, 1, id);
    sqlite3_bind_int(st, 2, owner_id);
    sqlite3_bind_int64(st, 3, (sqlite3_int64)now);
    sqlite3_step(st);
    sqlite3_finalize(st);

    pthread_mutex_unlock(&db->lock);
    *room_id = id;
    return 0;
}

int rt_db_join_room(rt_db_t *db, int room_id, int user_id,
                    const char *password, char *err, size_t err_size)
{
    if (!db) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db,
            "SELECT is_private,password_hash,password_salt FROM rooms WHERE id=?",
            -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    if (sqlite3_step(st) != SQLITE_ROW) {
        sqlite3_finalize(st);
        set_err(err, err_size, "존재하지 않는 채팅방입니다.");
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    int is_private = sqlite3_column_int(st, 0);
    char hash[RT_SHA256_HEX] = {0}, salt[RT_SALT_HEX] = {0};
    const unsigned char *h = sqlite3_column_text(st, 1);
    const unsigned char *s = sqlite3_column_text(st, 2);
    if (h) rt_strlcpy(hash, (const char *)h, sizeof(hash));
    if (s) rt_strlcpy(salt, (const char *)s, sizeof(salt));
    sqlite3_finalize(st);

    sqlite3_prepare_v2(db->db,
        "SELECT 1 FROM room_members WHERE room_id=? AND user_id=?",
        -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, user_id);
    int member = (sqlite3_step(st) == SQLITE_ROW);
    sqlite3_finalize(st);
    if (member) {
        pthread_mutex_unlock(&db->lock);
        return 0;
    }
    if (is_private) {
        if (!password || !*password || !rt_password_verify(password, salt, hash)) {
            set_err(err, err_size, "방 비밀번호가 올바르지 않습니다.");
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
    }

    sqlite3_prepare_v2(db->db,
        "INSERT INTO room_members (room_id,user_id,joined_at,last_read_id)"
        " VALUES (?,?,?,0)", -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, user_id);
    sqlite3_bind_int64(st, 3, (sqlite3_int64)time(NULL));
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    if (rc != SQLITE_DONE) {
        set_err(err, err_size, "채팅방 입장에 실패했습니다.");
        return -1;
    }
    return 0;
}

int rt_db_leave_room(rt_db_t *db, int room_id, int user_id)
{
    if (!db) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "SELECT is_system FROM rooms WHERE id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    int is_system = 0;
    if (sqlite3_step(st) == SQLITE_ROW) {
        is_system = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    if (is_system) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_prepare_v2(db->db,
        "DELETE FROM room_members WHERE room_id=? AND user_id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, user_id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc == SQLITE_DONE ? 0 : -1;
}

int rt_db_is_member(rt_db_t *db, int room_id, int user_id)
{
    if (!db) {
        return 0;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db,
        "SELECT 1 FROM room_members WHERE room_id=? AND user_id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, user_id);
    int member = (sqlite3_step(st) == SQLITE_ROW);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return member;
}

int rt_db_get_room(rt_db_t *db, int room_id, int user_id, rt_room_t *out)
{
    if (!db || !out) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    const char *sql =
        "SELECT r.id,r.name,r.topic,r.owner_id,COALESCE(u.nickname,'system'),"
        " r.is_private,r.is_system,"
        " EXISTS(SELECT 1 FROM room_members m WHERE m.room_id=r.id AND m.user_id=?2),"
        " (SELECT COUNT(*) FROM room_members m2 WHERE m2.room_id=r.id),"
        " CASE WHEN EXISTS(SELECT 1 FROM room_members m3"
        "                  WHERE m3.room_id=r.id AND m3.user_id=?2)"
        "      THEN (SELECT COUNT(*) FROM messages msg WHERE msg.room_id=r.id AND msg.id >"
        "            COALESCE((SELECT last_read_id FROM room_members m4"
        "                      WHERE m4.room_id=r.id AND m4.user_id=?2),0))"
        "      ELSE 0 END"
        " FROM rooms r LEFT JOIN users u ON u.id=r.owner_id WHERE r.id=?1";
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, user_id);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        memset(out, 0, sizeof(*out));
        out->id = sqlite3_column_int(st, 0);
        rt_strlcpy(out->name, (const char *)sqlite3_column_text(st, 1), sizeof(out->name));
        rt_strlcpy(out->topic, (const char *)sqlite3_column_text(st, 2), sizeof(out->topic));
        out->owner_id = sqlite3_column_int(st, 3);
        rt_strlcpy(out->owner_name, (const char *)sqlite3_column_text(st, 4),
                   sizeof(out->owner_name));
        out->is_private = sqlite3_column_int(st, 5);
        out->is_system = sqlite3_column_int(st, 6);
        out->is_member = sqlite3_column_int(st, 7);
        out->member_count = sqlite3_column_int(st, 8);
        out->unread = sqlite3_column_int(st, 9);
        rc = 0;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc;
}

int rt_db_room_users(rt_db_t *db, int room_id, rt_user_t **out, int *count)
{
    if (!db || !out || !count) {
        return -1;
    }
    *out = NULL;
    *count = 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    char sql[512];
    snprintf(sql, sizeof(sql),
             "SELECT " USER_COLS " FROM room_members rm JOIN users u ON u.id=rm.user_id"
             " WHERE rm.room_id=? ORDER BY u.nickname");
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    int cap = 0, n = 0;
    rt_user_t *arr = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap && grow((void **)&arr, &cap, sizeof(*arr)) != 0) {
            free(arr);
            sqlite3_finalize(st);
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
        user_from_stmt(st, &arr[n], NULL, 0, NULL, 0);
        ++n;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    *out = arr;
    *count = n;
    return 0;
}

int rt_db_room_member_ids(rt_db_t *db, int room_id, int **ids, int *count)
{
    if (!db || !ids || !count) {
        return -1;
    }
    *ids = NULL;
    *count = 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db,
        "SELECT user_id FROM room_members WHERE room_id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    int cap = 0, n = 0;
    int *arr = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap) {
            int next = cap ? cap * 2 : 8;
            int *p = realloc(arr, (size_t)next * sizeof(*p));
            if (!p) {
                free(arr);
                sqlite3_finalize(st);
                pthread_mutex_unlock(&db->lock);
                return -1;
            }
            arr = p;
            cap = next;
        }
        arr[n++] = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    *ids = arr;
    *count = n;
    return 0;
}

int rt_db_unread_count(rt_db_t *db, int room_id, int user_id)
{
    if (!db) {
        return 0;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db,
        "SELECT COUNT(*) FROM messages"
        " WHERE room_id=? AND id > COALESCE("
        "  (SELECT last_read_id FROM room_members WHERE room_id=? AND user_id=?),0)",
        -1, &st, NULL);
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, room_id);
    sqlite3_bind_int(st, 3, user_id);
    int n = 0;
    if (sqlite3_step(st) == SQLITE_ROW) {
        n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return n;
}

int rt_db_insert_message(rt_db_t *db, int room_id, int sender_id, int kind,
                         const char *text, int file_id, long long *msg_id)
{
    if (!db || !text) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db,
            "INSERT INTO messages (room_id,sender_id,kind,content,file_id,created_at)"
            " VALUES (?,?,?,?,?,?)", -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, sender_id);
    sqlite3_bind_int(st, 3, kind);
    sqlite3_bind_text(st, 4, text, -1, SQLITE_TRANSIENT);
    if (file_id > 0) {
        sqlite3_bind_int(st, 5, file_id);
    } else {
        sqlite3_bind_null(st, 5);
    }
    sqlite3_bind_int64(st, 6, (sqlite3_int64)time(NULL));
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    long long id = (long long)sqlite3_last_insert_rowid(db->db);
    pthread_mutex_unlock(&db->lock);
    if (msg_id) {
        *msg_id = id;
    }
    return 0;
}

int rt_db_history(rt_db_t *db, int room_id, long long before_id, int limit,
                  rt_message_t **out, int *count)
{
    if (!db || !out || !count) {
        return -1;
    }
    *out = NULL;
    *count = 0;
    if (limit <= 0 || limit > RT_MAX_HISTORY) {
        limit = 50;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT m.id,m.room_id,m.sender_id,COALESCE(u.nickname,'unknown'),"
        " m.kind,COALESCE(m.file_id,0),m.created_at,m.content"
        " FROM messages m LEFT JOIN users u ON u.id=m.sender_id"
        " WHERE m.room_id=? AND (?=0 OR m.id<?)"
        " ORDER BY m.id DESC LIMIT ?";
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int64(st, 2, before_id);
    sqlite3_bind_int64(st, 3, before_id);
    sqlite3_bind_int(st, 4, limit);
    int cap = 0, n = 0;
    rt_message_t *arr = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap && grow((void **)&arr, &cap, sizeof(*arr)) != 0) {
            free(arr);
            sqlite3_finalize(st);
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
        rt_message_t *m = &arr[n];
        memset(m, 0, sizeof(*m));
        m->id = sqlite3_column_int64(st, 0);
        m->room_id = sqlite3_column_int(st, 1);
        m->sender_id = sqlite3_column_int(st, 2);
        rt_strlcpy(m->sender_name, (const char *)sqlite3_column_text(st, 3),
                   sizeof(m->sender_name));
        m->kind = sqlite3_column_int(st, 4);
        m->file_id = sqlite3_column_int(st, 5);
        m->created_at = (time_t)sqlite3_column_int64(st, 6);
        rt_strlcpy(m->text, (const char *)sqlite3_column_text(st, 7),
                   sizeof(m->text));
        ++n;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);

    /* 최신순으로 읽었으므로 오름차순으로 뒤집는다. */
    for (int i = 0; i < n / 2; ++i) {
        rt_message_t tmp = arr[i];
        arr[i] = arr[n - 1 - i];
        arr[n - 1 - i] = tmp;
    }
    *out = arr;
    *count = n;
    return 0;
}

void rt_db_free_messages(rt_message_t *msgs)
{
    free(msgs);
}

int rt_db_mark_read(rt_db_t *db, int room_id, int user_id, long long msg_id)
{
    if (!db) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db,
        "UPDATE room_members SET last_read_id=?"
        " WHERE room_id=? AND user_id=? AND last_read_id<?", -1, &st, NULL);
    sqlite3_bind_int64(st, 1, msg_id);
    sqlite3_bind_int(st, 2, room_id);
    sqlite3_bind_int(st, 3, user_id);
    sqlite3_bind_int64(st, 4, msg_id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc == SQLITE_DONE ? 0 : -1;
}

int rt_db_add_file(rt_db_t *db, int room_id, int uploader_id,
                   const char *name, uint64_t size, const char *sha256,
                   const char *path, int *file_id)
{
    if (!db || !name || !sha256 || !path) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db->db,
            "INSERT INTO files (room_id,uploader_id,name,size,sha256,stored_path,created_at)"
            " VALUES (?,?,?,?,?,?,?)", -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    sqlite3_bind_int(st, 2, uploader_id);
    sqlite3_bind_text(st, 3, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 4, (sqlite3_int64)size);
    sqlite3_bind_text(st, 5, sha256, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 6, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 7, (sqlite3_int64)time(NULL));
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    int id = (int)sqlite3_last_insert_rowid(db->db);
    pthread_mutex_unlock(&db->lock);
    if (file_id) {
        *file_id = id;
    }
    return 0;
}

int rt_db_list_files(rt_db_t *db, int room_id, rt_file_t **out, int *count)
{
    if (!db || !out || !count) {
        return -1;
    }
    *out = NULL;
    *count = 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT f.id,f.room_id,f.uploader_id,COALESCE(u.nickname,'unknown'),"
        " f.name,f.size,f.sha256,f.stored_path,f.created_at"
        " FROM files f LEFT JOIN users u ON u.id=f.uploader_id"
        " WHERE f.room_id=? ORDER BY f.id DESC";
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, room_id);
    int cap = 0, n = 0;
    rt_file_t *arr = NULL;
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (n == cap && grow((void **)&arr, &cap, sizeof(*arr)) != 0) {
            free(arr);
            sqlite3_finalize(st);
            pthread_mutex_unlock(&db->lock);
            return -1;
        }
        rt_file_t *f = &arr[n];
        memset(f, 0, sizeof(*f));
        f->id = sqlite3_column_int(st, 0);
        f->room_id = sqlite3_column_int(st, 1);
        f->uploader_id = sqlite3_column_int(st, 2);
        rt_strlcpy(f->uploader_name, (const char *)sqlite3_column_text(st, 3),
                   sizeof(f->uploader_name));
        rt_strlcpy(f->name, (const char *)sqlite3_column_text(st, 4),
                   sizeof(f->name));
        f->size = (uint64_t)sqlite3_column_int64(st, 5);
        rt_strlcpy(f->sha256, (const char *)sqlite3_column_text(st, 6),
                   sizeof(f->sha256));
        rt_strlcpy(f->path, (const char *)sqlite3_column_text(st, 7),
                   sizeof(f->path));
        f->created_at = (time_t)sqlite3_column_int64(st, 8);
        ++n;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    *out = arr;
    *count = n;
    return 0;
}

void rt_db_free_files(rt_file_t *files)
{
    free(files);
}

int rt_db_get_file(rt_db_t *db, int file_id, rt_file_t *out)
{
    if (!db || !out) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    const char *sql =
        "SELECT f.id,f.room_id,f.uploader_id,COALESCE(u.nickname,'unknown'),"
        " f.name,f.size,f.sha256,f.stored_path,f.created_at"
        " FROM files f LEFT JOIN users u ON u.id=f.uploader_id WHERE f.id=?";
    if (sqlite3_prepare_v2(db->db, sql, -1, &st, NULL) != SQLITE_OK) {
        pthread_mutex_unlock(&db->lock);
        return -1;
    }
    sqlite3_bind_int(st, 1, file_id);
    int rc = -1;
    if (sqlite3_step(st) == SQLITE_ROW) {
        memset(out, 0, sizeof(*out));
        out->id = sqlite3_column_int(st, 0);
        out->room_id = sqlite3_column_int(st, 1);
        out->uploader_id = sqlite3_column_int(st, 2);
        rt_strlcpy(out->uploader_name, (const char *)sqlite3_column_text(st, 3),
                   sizeof(out->uploader_name));
        rt_strlcpy(out->name, (const char *)sqlite3_column_text(st, 4),
                   sizeof(out->name));
        out->size = (uint64_t)sqlite3_column_int64(st, 5);
        rt_strlcpy(out->sha256, (const char *)sqlite3_column_text(st, 6),
                   sizeof(out->sha256));
        rt_strlcpy(out->path, (const char *)sqlite3_column_text(st, 7),
                   sizeof(out->path));
        out->created_at = (time_t)sqlite3_column_int64(st, 8);
        rc = 0;
    }
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc;
}

int rt_db_set_ban(rt_db_t *db, int user_id, int banned)
{
    if (!db) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "UPDATE users SET banned=? WHERE id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, banned ? 1 : 0);
    sqlite3_bind_int(st, 2, user_id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc == SQLITE_DONE ? 0 : -1;
}

int rt_db_set_role(rt_db_t *db, int user_id, int role)
{
    if (!db) {
        return -1;
    }
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "UPDATE users SET role=? WHERE id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, role);
    sqlite3_bind_int(st, 2, user_id);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return rc == SQLITE_DONE ? 0 : -1;
}

int rt_db_count_users(rt_db_t *db)
{
    if (!db) return 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "SELECT COUNT(*) FROM users", -1, &st, NULL);
    int n = 0;
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return n;
}

int rt_db_count_rooms(rt_db_t *db)
{
    if (!db) return 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "SELECT COUNT(*) FROM rooms", -1, &st, NULL);
    int n = 0;
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return n;
}

int rt_db_get_bot_id(rt_db_t *db)
{
    if (!db) return 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "SELECT id FROM users WHERE username='retrobot'",
                       -1, &st, NULL);
    int id = 0;
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return id;
}

int rt_db_get_lobby_id(rt_db_t *db)
{
    if (!db) return 0;
    pthread_mutex_lock(&db->lock);
    sqlite3_stmt *st = NULL;
    sqlite3_prepare_v2(db->db, "SELECT id FROM rooms WHERE name='lobby'",
                       -1, &st, NULL);
    int id = 0;
    if (sqlite3_step(st) == SQLITE_ROW) id = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    pthread_mutex_unlock(&db->lock);
    return id;
}
