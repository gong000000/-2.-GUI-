/*
 * RetroTalk - files.c
 * 파일 업로드/다운로드, 이어받기, SHA-256 무결성 검증.
 *
 * 업로드: 클라이언트 -> 서버 (FILE_UPLOAD_BEGIN / CHUNK / END)
 * 다운로드: 서버 -> 클라이언트 (FILE_DOWNLOAD, offset부터 스트리밍)
 * 다운로드 중단 후 offset을 바꿔 다시 요청하면 이어받기가 된다.
 */
#include "server.h"

#include "crypto.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct rt_upload {
    uint32_t          id;
    int               user_id;
    int               room_id;
    char              name[RT_MAX_FILENAME];
    char              path[PATH_MAX];
    uint64_t          size;
    uint64_t          received;
    uint64_t          last_progress_mb;
    char              expected_sha[RT_SHA256_HEX];
    rt_sha256_ctx_t   sha;
    int               fd;
    struct rt_upload *next;
} rt_upload_t;

typedef struct rt_download {
    uint32_t            id;
    int                 user_id;
    int                 file_id;
    _Atomic int         cancel;
    struct rt_download *next;
} rt_download_t;

typedef struct {
    rt_server_t  *s;
    rt_client_t  *c;
    rt_download_t *download;
    uint32_t      transfer_id;
    int           file_id;
    int           room_id;
    char          name[RT_MAX_FILENAME];
    char          path[PATH_MAX];
    uint64_t      size;
    char          sha256[RT_SHA256_HEX];
    uint64_t      offset;
} download_job_t;

static uint32_t parse_u32(const char *s, uint32_t fallback)
{
    if (!s || !*s) return fallback;
    char *end = NULL;
    errno = 0;
    unsigned long v = strtoul(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v > UINT32_MAX) {
        return fallback;
    }
    return (uint32_t)v;
}

static uint64_t parse_u64(const char *s, uint64_t fallback)
{
    if (!s || !*s) return fallback;
    char *end = NULL;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') {
        return fallback;
    }
    return (uint64_t)v;
}

static int valid_sha256(const char *s)
{
    uint8_t tmp[32];
    return s && strlen(s) == 64 &&
           rt_hex_decode(s, tmp, sizeof(tmp)) == 32;
}

static rt_upload_t *upload_find_locked(rt_server_t *s, int user_id, uint32_t id)
{
    for (rt_upload_t *u = s->uploads; u; u = u->next) {
        if (u->user_id == user_id && u->id == id) {
            return u;
        }
    }
    return NULL;
}

static void upload_destroy(rt_upload_t *u, int remove_file)
{
    if (!u) return;
    if (u->fd >= 0) {
        close(u->fd);
        u->fd = -1;
    }
    rt_sha256_abort(&u->sha);
    if (remove_file && u->path[0]) {
        unlink(u->path);
    }
    free(u);
}

/* uploads_lock을 잡은 상태에서 호출한다. */
static void upload_remove_locked(rt_server_t *s, rt_upload_t *u, int remove_file)
{
    rt_upload_t **pp = &s->uploads;
    while (*pp && *pp != u) {
        pp = &(*pp)->next;
    }
    if (*pp) {
        *pp = u->next;
    }
    upload_destroy(u, remove_file);
}

static void broadcast_file_list(rt_server_t *s, int room_id)
{
    int *ids = NULL;
    int n = 0;
    if (rt_db_room_member_ids(&s->db, room_id, &ids, &n) != 0) {
        return;
    }
    for (int i = 0; i < n; ++i) {
        rt_client_t *c = rt_server_find_client(s, ids[i]);
        if (c) {
            rt_server_send_file_list(s, c, room_id);
            rt_client_unref(c);
        }
    }
    free(ids);
}

void rt_files_init(rt_server_t *s)
{
    s->uploads = NULL;
    s->downloads = NULL;
}

void rt_files_destroy(rt_server_t *s)
{
    if (!s) return;

    pthread_mutex_lock(&s->uploads_lock);
    rt_upload_t *u = s->uploads;
    while (u) {
        rt_upload_t *next = u->next;
        upload_destroy(u, 1);
        u = next;
    }
    s->uploads = NULL;
    pthread_mutex_unlock(&s->uploads_lock);

    pthread_mutex_lock(&s->downloads_lock);
    for (rt_download_t *d = s->downloads; d; d = d->next) {
        atomic_store(&d->cancel, 1);
    }
    pthread_mutex_unlock(&s->downloads_lock);

    /* 다운로드 스레드가 스스로 목록에서 빠져나올 때까지 잠시 기다린다. */
    for (int i = 0; i < 40; ++i) {
        pthread_mutex_lock(&s->downloads_lock);
        int left = (s->downloads != NULL);
        pthread_mutex_unlock(&s->downloads_lock);
        if (!left) break;
        usleep(50 * 1000);
    }
}

void rt_files_cleanup_user(rt_server_t *s, int user_id)
{
    pthread_mutex_lock(&s->uploads_lock);
    rt_upload_t **pp = &s->uploads;
    while (*pp) {
        rt_upload_t *u = *pp;
        if (u->user_id == user_id) {
            *pp = u->next;
            upload_destroy(u, 1);
        } else {
            pp = &u->next;
        }
    }
    pthread_mutex_unlock(&s->uploads_lock);

    pthread_mutex_lock(&s->downloads_lock);
    for (rt_download_t *d = s->downloads; d; d = d->next) {
        if (d->user_id == user_id) {
            atomic_store(&d->cancel, 1);
        }
    }
    pthread_mutex_unlock(&s->downloads_lock);
}

int rt_files_cancel(rt_server_t *s, int user_id, uint32_t transfer_id)
{
    int found = 0;
    pthread_mutex_lock(&s->uploads_lock);
    rt_upload_t *u = upload_find_locked(s, user_id, transfer_id);
    if (u) {
        upload_remove_locked(s, u, 1);
        found = 1;
    }
    pthread_mutex_unlock(&s->uploads_lock);

    pthread_mutex_lock(&s->downloads_lock);
    for (rt_download_t *d = s->downloads; d; d = d->next) {
        if (d->user_id == user_id && d->id == transfer_id) {
            atomic_store(&d->cancel, 1);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&s->downloads_lock);
    return found ? 0 : -1;
}

void rt_files_upload_begin(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    if (f->count < 5) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "파일 업로드 필드가 부족합니다.");
        return;
    }
    uint32_t transfer_id = parse_u32(rt_fields_get(f, 0), 0);
    int room_id = rt_fields_get_int(f, 1, 0);
    const char *name = rt_fields_get(f, 2);
    uint64_t size = parse_u64(rt_fields_get(f, 3), UINT64_MAX);
    const char *sha = rt_fields_get(f, 4);

    if (transfer_id == 0 || room_id <= 0) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "잘못된 전송 번호입니다.");
        return;
    }
    if (!rt_db_is_member(&s->db, room_id, c->user_id)) {
        rt_client_send_error(c, RT_ERR_PERMISSION, "채팅방에 참여하고 있지 않습니다.");
        return;
    }
    if (!rt_validate_filename(name)) {
        rt_client_send_error(c, RT_ERR_FILE, "파일 이름이 올바르지 않습니다.");
        return;
    }
    if (size > RT_MAX_FILE_SIZE) {
        char msg[128];
        char limit[64];
        rt_format_size(RT_MAX_FILE_SIZE, limit, sizeof(limit));
        snprintf(msg, sizeof(msg), "파일은 %s 이하만 전송할 수 있습니다.", limit);
        rt_client_send_error(c, RT_ERR_FILE, msg);
        return;
    }
    if (!valid_sha256(sha)) {
        rt_client_send_error(c, RT_ERR_FILE, "SHA-256 값이 올바르지 않습니다.");
        return;
    }

    char safe[RT_MAX_FILENAME];
    rt_sanitize_filename(name, safe, sizeof(safe));
    char path[PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s/%d_%u_%s",
                     s->cfg.files_dir, c->user_id, transfer_id, safe);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        rt_client_send_error(c, RT_ERR_FILE, "파일 경로가 너무 깁니다.");
        return;
    }

    rt_upload_t *u = calloc(1, sizeof(*u));
    if (!u) {
        rt_client_send_error(c, RT_ERR_SERVER, "메모리가 부족합니다.");
        return;
    }
    u->id = transfer_id;
    u->user_id = c->user_id;
    u->room_id = room_id;
    rt_strlcpy(u->name, name, sizeof(u->name));
    rt_strlcpy(u->path, path, sizeof(u->path));
    u->size = size;
    u->received = 0;
    rt_strlcpy(u->expected_sha, sha, sizeof(u->expected_sha));

    pthread_mutex_lock(&s->uploads_lock);
    if (upload_find_locked(s, c->user_id, transfer_id)) {
        pthread_mutex_unlock(&s->uploads_lock);
        free(u);
        rt_client_send_error(c, RT_ERR_DUPLICATE, "이미 진행 중인 전송 번호입니다.");
        return;
    }
    u->fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (u->fd < 0) {
        pthread_mutex_unlock(&s->uploads_lock);
        free(u);
        rt_client_send_error(c, RT_ERR_FILE, "업로드 파일을 만들 수 없습니다.");
        return;
    }
    if (rt_sha256_start(&u->sha) != 0) {
        close(u->fd);
        unlink(path);
        pthread_mutex_unlock(&s->uploads_lock);
        free(u);
        rt_client_send_error(c, RT_ERR_SERVER, "SHA-256 초기화에 실패했습니다.");
        return;
    }
    u->next = s->uploads;
    s->uploads = u;
    pthread_mutex_unlock(&s->uploads_lock);

    char tid[16];
    snprintf(tid, sizeof(tid), "%u", transfer_id);
    const char *fields[1] = {tid};
    rt_client_send_fields(c, RT_S2C_FILE_UPLOAD_READY, fields, 1);
    RT_INFO("upload begin: %s (%llu bytes) by %s",
            name, (unsigned long long)size, c->username);
}

void rt_files_upload_chunk(rt_client_t *c, const uint8_t *payload, uint32_t len)
{
    rt_server_t *s = c->server;
    uint32_t transfer_id = 0;
    uint64_t offset = 0;
    const uint8_t *data = NULL;
    uint32_t data_len = 0;
    if (rt_parse_file_chunk(payload, len, &transfer_id, &offset,
                            &data, &data_len) != 0) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "파일 청크 형식이 잘못되었습니다.");
        return;
    }

    int send_progress = 0;
    uint64_t received = 0, total = 0;

    pthread_mutex_lock(&s->uploads_lock);
    rt_upload_t *u = upload_find_locked(s, c->user_id, transfer_id);
    if (!u) {
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "진행 중인 업로드가 없습니다.");
        return;
    }
    if (offset != u->received || data_len > u->size - u->received) {
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_FILE, "업로드 오프셋이 올바르지 않습니다.");
        return;
    }

    size_t written = 0;
    while (written < data_len) {
        ssize_t n = write(u->fd, data + written, data_len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            upload_remove_locked(s, u, 1);
            pthread_mutex_unlock(&s->uploads_lock);
            rt_client_send_error(c, RT_ERR_FILE, "파일 쓰기에 실패했습니다.");
            return;
        }
        written += (size_t)n;
    }
    if (rt_sha256_update(&u->sha, data, data_len) != 0) {
        upload_remove_locked(s, u, 1);
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_SERVER, "SHA-256 갱신에 실패했습니다.");
        return;
    }
    u->received += data_len;
    received = u->received;
    total = u->size;
    uint64_t mb = received / (1024 * 1024);
    if (mb != u->last_progress_mb || received == total) {
        u->last_progress_mb = mb;
        send_progress = 1;
    }
    pthread_mutex_unlock(&s->uploads_lock);

    if (send_progress) {
        char tid[16], recvbuf[32], totalbuf[32];
        snprintf(tid, sizeof(tid), "%u", transfer_id);
        snprintf(recvbuf, sizeof(recvbuf), "%llu", (unsigned long long)received);
        snprintf(totalbuf, sizeof(totalbuf), "%llu", (unsigned long long)total);
        const char *fields[3] = {tid, recvbuf, totalbuf};
        rt_client_send_fields(c, RT_S2C_FILE_PROGRESS, fields, 3);
    }
}

void rt_files_upload_end(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    uint32_t transfer_id = parse_u32(rt_fields_get(f, 0), 0);
    if (transfer_id == 0) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "전송 번호가 없습니다.");
        return;
    }

    char name[RT_MAX_FILENAME];
    char path[PATH_MAX];
    char sha[RT_SHA256_HEX];
    uint64_t size = 0;
    int room_id = 0;

    pthread_mutex_lock(&s->uploads_lock);
    rt_upload_t *u = upload_find_locked(s, c->user_id, transfer_id);
    if (!u) {
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "진행 중인 업로드가 없습니다.");
        return;
    }
    if (u->received != u->size) {
        upload_remove_locked(s, u, 1);
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_FILE, "파일 크기가 일치하지 않습니다.");
        return;
    }
    if (rt_sha256_finish(&u->sha, sha) != 0) {
        upload_remove_locked(s, u, 1);
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_SERVER, "SHA-256 계산에 실패했습니다.");
        return;
    }
    if (!rt_constant_time_eq(sha, u->expected_sha, 64)) {
        upload_remove_locked(s, u, 1);
        pthread_mutex_unlock(&s->uploads_lock);
        rt_client_send_error(c, RT_ERR_FILE, "파일 체크섬이 일치하지 않습니다.");
        return;
    }

    rt_strlcpy(name, u->name, sizeof(name));
    rt_strlcpy(path, u->path, sizeof(path));
    size = u->size;
    room_id = u->room_id;
    if (u->fd >= 0) {
        close(u->fd);
        u->fd = -1;
    }
    upload_remove_locked(s, u, 0);
    pthread_mutex_unlock(&s->uploads_lock);

    int file_id = 0;
    if (rt_db_add_file(&s->db, room_id, c->user_id, name, size, sha,
                       path, &file_id) != 0) {
        unlink(path);
        rt_client_send_error(c, RT_ERR_SERVER, "파일 메타데이터 저장에 실패했습니다.");
        return;
    }

    long long msg_id = 0;
    if (rt_db_insert_message(&s->db, room_id, c->user_id, RT_KIND_FILE,
                             name, file_id, &msg_id) != 0) {
        rt_client_send_error(c, RT_ERR_SERVER, "파일 메시지 저장에 실패했습니다.");
        return;
    }

    rt_message_t m;
    memset(&m, 0, sizeof(m));
    m.id = msg_id;
    m.room_id = room_id;
    m.sender_id = c->user_id;
    rt_strlcpy(m.sender_name, c->nickname, sizeof(m.sender_name));
    m.kind = RT_KIND_FILE;
    m.file_id = file_id;
    m.created_at = time(NULL);
    rt_strlcpy(m.text, name, sizeof(m.text));
    rt_server_broadcast_chat(s, room_id, &m);

    char tid[16], fid[16];
    snprintf(tid, sizeof(tid), "%u", transfer_id);
    snprintf(fid, sizeof(fid), "%d", file_id);
    const char *done[3] = {tid, fid, sha};
    rt_client_send_fields(c, RT_S2C_FILE_DONE, done, 3);

    broadcast_file_list(s, room_id);
    RT_INFO("upload done: %s (%llu bytes, file_id=%d) by %s",
            name, (unsigned long long)size, file_id, c->username);
}

static int download_cancelled(rt_server_t *s, int user_id, uint32_t id)
{
    int cancelled = 0;
    pthread_mutex_lock(&s->downloads_lock);
    rt_download_t *found = NULL;
    for (rt_download_t *d = s->downloads; d; d = d->next) {
        if (d->user_id == user_id && d->id == id) {
            found = d;
            break;
        }
    }
    if (!found || atomic_load(&found->cancel)) {
        cancelled = 1;
    }
    pthread_mutex_unlock(&s->downloads_lock);
    return cancelled;
}

static void download_remove(rt_server_t *s, rt_download_t *d)
{
    if (!s || !d) return;
    pthread_mutex_lock(&s->downloads_lock);
    rt_download_t **pp = &s->downloads;
    while (*pp && *pp != d) {
        pp = &(*pp)->next;
    }
    if (*pp) {
        *pp = d->next;
    }
    pthread_mutex_unlock(&s->downloads_lock);
    free(d);
}

static void *download_thread(void *arg)
{
    download_job_t *job = arg;
    rt_client_t *c = job->c;
    rt_server_t *s = job->s;
    int fd = open(job->path, O_RDONLY);
    if (fd < 0) {
        rt_client_send_error(c, RT_ERR_FILE, "파일을 열 수 없습니다.");
        goto cleanup;
    }

    char tid[16], fid[16], sizebuf[32], offbuf[32];
    snprintf(tid, sizeof(tid), "%u", job->transfer_id);
    snprintf(fid, sizeof(fid), "%d", job->file_id);
    snprintf(sizebuf, sizeof(sizebuf), "%llu", (unsigned long long)job->size);
    snprintf(offbuf, sizeof(offbuf), "%llu", (unsigned long long)job->offset);
    const char *ready[6] = {tid, fid, job->name, sizebuf, job->sha256, offbuf};
    if (rt_client_send_fields(c, RT_S2C_FILE_READY, ready, 6) != 0) {
        close(fd);
        goto cleanup;
    }

    if (lseek(fd, (off_t)job->offset, SEEK_SET) < 0) {
        close(fd);
        rt_client_send_error(c, RT_ERR_FILE, "파일 위치를 이동할 수 없습니다.");
        goto cleanup;
    }

    uint8_t buf[RT_FILE_CHUNK];
    uint64_t offset = job->offset;
    int ok = 1;
    while (offset < job->size) {
        if (atomic_load(&c->closing) ||
            download_cancelled(s, c->user_id, job->transfer_id)) {
            ok = 0;
            break;
        }
        size_t want = sizeof(buf);
        if (job->size - offset < want) {
            want = (size_t)(job->size - offset);
        }
        ssize_t n = read(fd, buf, want);
        if (n < 0) {
            if (errno == EINTR) continue;
            rt_client_send_error(c, RT_ERR_FILE, "파일 읽기에 실패했습니다.");
            ok = 0;
            break;
        }
        if (n == 0) {
            break;
        }
        rt_pb_t b;
        rt_pb_init(&b);
        if (rt_pb_add_u32(&b, job->transfer_id) != 0 ||
            rt_pb_add_u64(&b, offset) != 0 ||
            rt_pb_add_u32(&b, (uint32_t)n) != 0 ||
            rt_pb_add_bytes(&b, buf, (size_t)n) != 0) {
            rt_pb_free(&b);
            ok = 0;
            break;
        }
        int rc = rt_client_send(c, RT_S2C_FILE_CHUNK, &b);
        rt_pb_free(&b);
        if (rc != 0) {
            ok = 0;
            break;
        }
        offset += (uint64_t)n;
    }
    close(fd);

    if (ok && offset == job->size) {
        const char *done[3] = {tid, fid, job->sha256};
        rt_client_send_fields(c, RT_S2C_FILE_DONE, done, 3);
    }
    RT_INFO("download %s: %s (%llu/%llu)",
            ok ? "done" : "cancelled", job->name,
            (unsigned long long)offset, (unsigned long long)job->size);

cleanup:
    download_remove(s, job->download);
    rt_client_unref(c);
    free(job);
    return NULL;
}

void rt_files_download_begin(rt_client_t *c, const rt_fields_t *f)
{
    rt_server_t *s = c->server;
    uint32_t transfer_id = parse_u32(rt_fields_get(f, 0), 0);
    int file_id = rt_fields_get_int(f, 1, 0);
    uint64_t offset = parse_u64(rt_fields_get(f, 2), 0);
    if (transfer_id == 0 || file_id <= 0) {
        rt_client_send_error(c, RT_ERR_PROTOCOL, "다운로드 필드가 올바르지 않습니다.");
        return;
    }

    rt_file_t file;
    if (rt_db_get_file(&s->db, file_id, &file) != 0) {
        rt_client_send_error(c, RT_ERR_NOT_FOUND, "파일을 찾을 수 없습니다.");
        return;
    }
    if (!rt_db_is_member(&s->db, file.room_id, c->user_id)) {
        rt_client_send_error(c, RT_ERR_PERMISSION, "이 채팅방의 파일이 아닙니다.");
        return;
    }
    if (offset > file.size) {
        rt_client_send_error(c, RT_ERR_FILE, "다운로드 오프셋이 파일 크기를 넘습니다.");
        return;
    }

    rt_download_t *d = calloc(1, sizeof(*d));
    if (!d) {
        rt_client_send_error(c, RT_ERR_SERVER, "메모리가 부족합니다.");
        return;
    }
    d->id = transfer_id;
    d->user_id = c->user_id;
    d->file_id = file_id;
    atomic_init(&d->cancel, 0);

    pthread_mutex_lock(&s->downloads_lock);
    for (rt_download_t *it = s->downloads; it; it = it->next) {
        if (it->user_id == c->user_id && it->id == transfer_id) {
            pthread_mutex_unlock(&s->downloads_lock);
            free(d);
            rt_client_send_error(c, RT_ERR_DUPLICATE,
                                 "이미 진행 중인 전송 번호입니다.");
            return;
        }
    }
    d->next = s->downloads;
    s->downloads = d;
    pthread_mutex_unlock(&s->downloads_lock);

    download_job_t *job = calloc(1, sizeof(*job));
    if (!job) {
        download_remove(s, d);
        rt_client_send_error(c, RT_ERR_SERVER, "메모리가 부족합니다.");
        return;
    }
    job->s = s;
    job->c = rt_client_ref(c);
    job->download = d;
    job->transfer_id = transfer_id;
    job->file_id = file_id;
    job->room_id = file.room_id;
    rt_strlcpy(job->name, file.name, sizeof(job->name));
    rt_strlcpy(job->path, file.path, sizeof(job->path));
    job->size = file.size;
    rt_strlcpy(job->sha256, file.sha256, sizeof(job->sha256));
    job->offset = offset;

    pthread_t tid;
    if (pthread_create(&tid, NULL, download_thread, job) != 0) {
        rt_client_unref(job->c);
        free(job);
        download_remove(s, d);
        rt_client_send_error(c, RT_ERR_SERVER, "다운로드 스레드를 만들 수 없습니다.");
        return;
    }
    pthread_detach(tid);
    RT_INFO("download begin: %s (%llu bytes from %llu) by %s",
            file.name, (unsigned long long)file.size,
            (unsigned long long)offset, c->username);
}
