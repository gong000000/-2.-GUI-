/*
 * RetroTalk - ui_files.c
 * 파일 업로드/다운로드 UI, 진행률, 일시정지/이어받기, SHA-256 검증.
 */
#include "client.h"

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void clear_listbox(GtkWidget *list)
{
    if (!list) return;
    GtkWidget *child = gtk_widget_get_first_child(list);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(list), child);
        child = next;
    }
}

static int active_transfer_count(rt_app_t *app)
{
    int n = 0;
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, app->transfers);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        rt_transfer_t *t = value;
        if (t->active) ++n;
    }
    return n;
}

static void update_expander(rt_app_t *app)
{
    if (!app->transfer_expander) return;
    char buf[64];
    snprintf(buf, sizeof(buf), "파일 전송 (%d)", active_transfer_count(app));
    gtk_expander_set_label(GTK_EXPANDER(app->transfer_expander), buf);
}

static void post_transfer_update(rt_app_t *app, rt_transfer_t *t,
                                 int state, const char *message)
{
    rt_net_event_t *ev = g_new0(rt_net_event_t, 1);
    ev->kind = RT_NET_TRANSFER_UPDATE;
    ev->app = app;
    ev->transfer_id = t->id;
    pthread_mutex_lock(&t->lock);
    ev->done = t->done;
    ev->total = t->total;
    pthread_mutex_unlock(&t->lock);
    ev->state = state;
    if (message) g_strlcpy(ev->message, message, sizeof(ev->message));
    g_idle_add(rt_net_event_cb, ev);
}

static void on_transfer_resume(rt_app_t *app, rt_transfer_t *t);
static void on_transfer_action(GtkButton *b, gpointer data);

static rt_transfer_t *transfer_new(rt_app_t *app, uint32_t id, int is_upload,
                                   const char *name, const char *path)
{
    rt_transfer_t *t = g_new0(rt_transfer_t, 1);
    t->app = app;
    t->id = id;
    t->is_upload = is_upload;
    t->active = 1;
    rt_strlcpy(t->name, name, sizeof(t->name));
    rt_strlcpy(t->path, path, sizeof(t->path));
    pthread_mutex_init(&t->lock, NULL);
    atomic_init(&t->cancel, 0);
    t->last_update = 0;

    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(box, 4);
    gtk_widget_set_margin_bottom(box, 4);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);

    GtkWidget *vb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(vb, TRUE);
    t->label = gtk_label_new(name);
    gtk_label_set_xalign(GTK_LABEL(t->label), 0.0f);
    gtk_label_set_ellipsize(GTK_LABEL(t->label), PANGO_ELLIPSIZE_MIDDLE);
    t->progress = gtk_progress_bar_new();
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(t->progress), 0.0);
    gtk_box_append(GTK_BOX(vb), t->label);
    gtk_box_append(GTK_BOX(vb), t->progress);
    gtk_box_append(GTK_BOX(box), vb);

    t->action = gtk_button_new_with_label("[취소]");
    gtk_widget_add_css_class(t->action, "retro-small-button");
    g_object_set_data(G_OBJECT(t->action), "transfer", t);
    g_signal_connect(t->action, "clicked", G_CALLBACK(on_transfer_action), app);
    gtk_box_append(GTK_BOX(box), t->action);

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    t->row = row;
    gtk_list_box_append(GTK_LIST_BOX(app->transfer_list), row);
    g_hash_table_insert(app->transfers, GUINT_TO_POINTER(t->id), t);
    gtk_expander_set_expanded(GTK_EXPANDER(app->transfer_expander), TRUE);
    update_expander(app);
    return t;
}

static void transfer_remove_row(rt_transfer_t *t)
{
    if (t->row) {
        GtkWidget *row = t->row;
        t->row = NULL;
        GtkWidget *parent = gtk_widget_get_parent(row);
        if (parent && GTK_IS_LIST_BOX(parent)) {
            gtk_list_box_remove(GTK_LIST_BOX(parent), row);
        }
    }
}

void rt_files_update_transfer(rt_app_t *app, uint32_t id,
                              uint64_t done, uint64_t total, int state,
                              const char *message)
{
    if (!app || !app->transfers) return;
    rt_transfer_t *t = g_hash_table_lookup(app->transfers,
                                           GUINT_TO_POINTER(id));
    if (!t) return;

    pthread_mutex_lock(&t->lock);
    if (done > t->done) t->done = done;
    if (total > 0) t->total = total;
    uint64_t d = t->done;
    uint64_t n = t->total;
    pthread_mutex_unlock(&t->lock);

    if (state == 1) {
        t->active = 0;
        t->paused = 0;
        t->complete = 1;
        t->failed = 0;
    } else if (state == 2) {
        t->active = 0;
        t->failed = 1;
    } else if (state == 3) {
        t->active = 0;
        if (t->is_upload) t->failed = 1;
        else t->paused = 1;
    } else {
        t->active = 1;
        t->failed = 0;
        t->paused = 0;
    }

    if (!t->row) return;

    double frac = n > 0 ? (double)d / (double)n : 0.0;
    if (frac > 1.0) frac = 1.0;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(t->progress), frac);

    char label[1024];
    char dbuf[64], nbuf[64];
    rt_format_size(d, dbuf, sizeof(dbuf));
    rt_format_size(n, nbuf, sizeof(nbuf));
    if (message && *message) {
        snprintf(label, sizeof(label), "%s — %s", t->name, message);
    } else if (t->complete) {
        if (t->is_upload)
            snprintf(label, sizeof(label), "%s — 업로드 완료 (%s)", t->name, nbuf);
        else
            snprintf(label, sizeof(label), "%s — 완료 (%s)", t->name, nbuf);
    } else if (t->failed) {
        snprintf(label, sizeof(label), "%s — 실패 (%s / %s)", t->name, dbuf, nbuf);
    } else if (t->paused) {
        snprintf(label, sizeof(label), "%s — 일시정지 (%s / %s)", t->name, dbuf, nbuf);
    } else {
        int pct = (int)(frac * 100.0);
        snprintf(label, sizeof(label), "%s — %d%% (%s / %s)", t->name, pct, dbuf, nbuf);
    }
    gtk_label_set_text(GTK_LABEL(t->label), label);

    if (t->active) {
        gtk_button_set_label(GTK_BUTTON(t->action), "[취소]");
    } else if (t->paused && !t->is_upload) {
        gtk_button_set_label(GTK_BUTTON(t->action), "[재개]");
    } else {
        gtk_button_set_label(GTK_BUTTON(t->action), "[확인]");
    }
    update_expander(app);
}

static void on_transfer_action(GtkButton *b, gpointer data)
{
    (void)data;
    rt_transfer_t *t = g_object_get_data(G_OBJECT(b), "transfer");
    if (!t) return;
    rt_app_t *app = t->app;

    if (t->active) {
        atomic_store(&t->cancel, 1);
        char idbuf[16];
        snprintf(idbuf, sizeof(idbuf), "%u", t->id);
        const char *fields[1] = {idbuf};
        rt_client_send_fields(app, RT_C2S_FILE_CANCEL, fields, 1);
        if (!t->is_upload) {
            if (t->fp) {
                fclose(t->fp);
                t->fp = NULL;
            }
            t->active = 0;
            t->paused = 1;
            rt_files_update_transfer(app, t->id, t->done, t->total, 3,
                                     "일시정지 — 재개 가능");
        } else {
            t->active = 0;
            rt_files_update_transfer(app, t->id, t->done, t->total, 3,
                                     "업로드 취소됨");
        }
        return;
    }

    if (t->paused && !t->is_upload) {
        on_transfer_resume(app, t);
        return;
    }

    transfer_remove_row(t);
    update_expander(app);
}

static void on_transfer_resume(rt_app_t *app, rt_transfer_t *t)
{
    uint32_t old_id = t->id;
    uint32_t new_id;
    do {
        new_id = (uint32_t)g_random_int_range(1, G_MAXINT);
    } while (g_hash_table_contains(app->transfers, GUINT_TO_POINTER(new_id)));

    g_hash_table_steal(app->transfers, GUINT_TO_POINTER(old_id));
    t->id = new_id;
    g_hash_table_insert(app->transfers, GUINT_TO_POINTER(t->id), t);
    t->active = 1;
    t->paused = 0;
    t->failed = 0;
    t->complete = 0;
    t->offset = t->done;

    char idbuf[16], fidbuf[16], offbuf[32];
    snprintf(idbuf, sizeof(idbuf), "%u", t->id);
    snprintf(fidbuf, sizeof(fidbuf), "%d", t->file_id);
    snprintf(offbuf, sizeof(offbuf), "%llu", (unsigned long long)t->offset);
    const char *fields[3] = {idbuf, fidbuf, offbuf};
    rt_client_send_fields(app, RT_C2S_FILE_DOWNLOAD, fields, 3);
    rt_files_update_transfer(app, t->id, t->done, t->total, 0,
                             "이어받기 시작...");
}

typedef struct {
    rt_app_t *app;
    rt_transfer_t *t;
} upload_job_t;

static void *upload_thread(void *arg)
{
    upload_job_t *job = arg;
    rt_app_t *app = job->app;
    rt_transfer_t *t = job->t;

    post_transfer_update(app, t, 0, "SHA-256 계산 중...");
    char sha[RT_SHA256_HEX];
    if (rt_sha256_file(t->path, sha) != 0) {
        post_transfer_update(app, t, 2, "파일 해시 계산 실패");
        g_free(job);
        return NULL;
    }
    rt_strlcpy(t->sha256, sha, sizeof(t->sha256));

    struct stat st;
    if (stat(t->path, &st) != 0) {
        post_transfer_update(app, t, 2, "파일 정보를 읽을 수 없음");
        g_free(job);
        return NULL;
    }
    pthread_mutex_lock(&t->lock);
    t->total = (uint64_t)st.st_size;
    t->done = 0;
    pthread_mutex_unlock(&t->lock);

    char idbuf[16], roombuf[16], sizebuf[32];
    snprintf(idbuf, sizeof(idbuf), "%u", t->id);
    snprintf(roombuf, sizeof(roombuf), "%d", t->room_id);
    snprintf(sizebuf, sizeof(sizebuf), "%llu", (unsigned long long)t->total);
    const char *begin[5] = {idbuf, roombuf, t->name, sizebuf, t->sha256};
    if (rt_client_send_fields(app, RT_C2S_FILE_UPLOAD_BEGIN, begin, 5) != 0) {
        post_transfer_update(app, t, 2, "업로드 시작 실패");
        g_free(job);
        return NULL;
    }

    FILE *fp = fopen(t->path, "rb");
    if (!fp) {
        post_transfer_update(app, t, 2, "파일을 열 수 없음");
        g_free(job);
        return NULL;
    }

    uint8_t buf[RT_FILE_CHUNK];
    uint64_t offset = 0;
    gint64 last = 0;
    int ok = 1;
    for (;;) {
        if (atomic_load(&t->cancel)) {
            ok = 0;
            break;
        }
        size_t n = fread(buf, 1, sizeof(buf), fp);
        if (n == 0) break;
        if (rt_client_send_file_chunk(app, RT_C2S_FILE_UPLOAD_CHUNK,
                                      t->id, offset, buf, (uint32_t)n) != 0) {
            ok = 0;
            break;
        }
        offset += (uint64_t)n;
        pthread_mutex_lock(&t->lock);
        t->done = offset;
        pthread_mutex_unlock(&t->lock);
        gint64 now = g_get_monotonic_time();
        if (now - last > 100 * G_TIME_SPAN_MILLISECOND) {
            last = now;
            post_transfer_update(app, t, 0, NULL);
        }
    }
    fclose(fp);

    if (!ok) {
        char cid[16];
        snprintf(cid, sizeof(cid), "%u", t->id);
        const char *cancel[1] = {cid};
        rt_client_send_fields(app, RT_C2S_FILE_CANCEL, cancel, 1);
        post_transfer_update(app, t, 3, "업로드 취소됨");
        g_free(job);
        return NULL;
    }

    const char *end[1] = {idbuf};
    rt_client_send_fields(app, RT_C2S_FILE_UPLOAD_END, end, 1);
    post_transfer_update(app, t, 0, "서버 확인 대기 중...");
    g_free(job);
    return NULL;
}

void rt_files_start_upload(rt_app_t *app, const char *path)
{
    if (!app || !path) return;
    if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        rt_ui_show_error(app, "일반 파일만 전송할 수 있습니다.");
        return;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        rt_ui_show_error(app, "파일 정보를 읽을 수 없습니다.");
        return;
    }
    if ((uint64_t)st.st_size > RT_MAX_FILE_SIZE) {
        char limit[64];
        rt_format_size(RT_MAX_FILE_SIZE, limit, sizeof(limit));
        rt_ui_show_error(app, "파일은 %s 이하만 전송할 수 있습니다.", limit);
        return;
    }

    const char *base = rt_basename(path);
    if (!base || !*base) {
        rt_ui_show_error(app, "파일 이름이 올바르지 않습니다.");
        return;
    }

    uint32_t id;
    do {
        id = (uint32_t)g_random_int_range(1, G_MAXINT);
    } while (g_hash_table_contains(app->transfers, GUINT_TO_POINTER(id)));

    rt_transfer_t *t = transfer_new(app, id, 1, base, path);
    t->room_id = app->current_room;
    t->total = (uint64_t)st.st_size;
    char sizebuf[64];
    rt_format_size((uint64_t)st.st_size, sizebuf, sizeof(sizebuf));
    rt_ui_set_status(app, "파일 업로드 시작: %s (%s)", base, sizebuf);
    update_expander(app);

    upload_job_t *job = g_new0(upload_job_t, 1);
    job->app = app;
    job->t = t;
    GThread *th = g_thread_new("upload", upload_thread, job);
    g_thread_unref(th);
}

static void start_download(rt_app_t *app, const rt_file_t *file, const char *path)
{
    uint32_t id;
    do {
        id = (uint32_t)g_random_int_range(1, G_MAXINT);
    } while (g_hash_table_contains(app->transfers, GUINT_TO_POINTER(id)));

    rt_transfer_t *t = transfer_new(app, id, 0, file->name, path);
    t->file_id = file->id;
    t->room_id = file->room_id;
    t->total = file->size;
    rt_strlcpy(t->sha256, file->sha256, sizeof(t->sha256));
    snprintf(t->part_path, sizeof(t->part_path), "%s.part", path);

    uint64_t offset = 0;
    struct stat st;
    if (stat(t->part_path, &st) == 0 && st.st_size > 0 &&
        (uint64_t)st.st_size <= file->size) {
        offset = (uint64_t)st.st_size;
    } else {
        unlink(t->part_path);
    }
    t->offset = offset;
    t->done = offset;

    char idbuf[16], fidbuf[16], offbuf[32];
    snprintf(idbuf, sizeof(idbuf), "%u", t->id);
    snprintf(fidbuf, sizeof(fidbuf), "%d", file->id);
    snprintf(offbuf, sizeof(offbuf), "%llu", (unsigned long long)offset);
    const char *fields[3] = {idbuf, fidbuf, offbuf};
    rt_client_send_fields(app, RT_C2S_FILE_DOWNLOAD, fields, 3);
    rt_files_update_transfer(app, t->id, offset, file->size, 0,
                             offset > 0 ? "이어받기 시작..." : "다운로드 시작...");
    rt_ui_set_status(app, "%s 다운로드 %s", file->name,
                     offset > 0 ? "(이어받기)" : "");
}

typedef struct {
    rt_app_t *app;
    rt_file_t file;
} download_ctx_t;

static void on_save_finished(GObject *source, GAsyncResult *res, gpointer data)
{
    download_ctx_t *ctx = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file) {
        char *path = g_file_get_path(file);
        if (path) {
            start_download(ctx->app, &ctx->file, path);
            g_free(path);
        }
        g_object_unref(file);
    } else if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        rt_ui_show_error(ctx->app, "저장 위치 오류: %s", error->message);
    }
    g_clear_error(&error);
    g_object_unref(source);
    g_free(ctx);
}

static void on_download_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    download_ctx_t *ctx = data;
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "파일 저장");
    gtk_file_dialog_set_initial_name(dlg, ctx->file.name);
    gtk_file_dialog_set_accept_label(dlg, "저장");
    gtk_file_dialog_save(dlg, GTK_WINDOW(ctx->app->window), NULL,
                         on_save_finished, ctx);
}

static void rebuild_file_dialog(rt_app_t *app)
{
    if (!app->file_list) return;
    clear_listbox(app->file_list);
    if (!app->files) {
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *l = gtk_label_new("아직 공유된 파일이 없습니다.");
        gtk_widget_set_margin_top(l, 8);
        gtk_widget_set_margin_bottom(l, 8);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), l);
        gtk_list_box_append(GTK_LIST_BOX(app->file_list), row);
        return;
    }
    for (GList *it = app->files; it; it = it->next) {
        rt_file_t *f = it->data;
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_top(box, 5);
        gtk_widget_set_margin_bottom(box, 5);
        gtk_widget_set_margin_start(box, 6);
        gtk_widget_set_margin_end(box, 6);

        GtkWidget *vb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_hexpand(vb, TRUE);
        GtkWidget *name = gtk_label_new(f->name);
        gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_MIDDLE);
        gtk_widget_add_css_class(name, "retro-file-name");
        char sz[64], when[64];
        rt_format_size(f->size, sz, sizeof(sz));
        rt_format_datetime(f->created_at, when, sizeof(when));
        char *meta = g_strdup_printf("%s · %s · %s", sz, f->uploader_name, when);
        GtkWidget *sub = gtk_label_new(meta);
        g_free(meta);
        gtk_label_set_xalign(GTK_LABEL(sub), 0.0f);
        gtk_widget_add_css_class(sub, "retro-file-meta");
        gtk_box_append(GTK_BOX(vb), name);
        gtk_box_append(GTK_BOX(vb), sub);

        GtkWidget *dl = gtk_button_new_with_label("[받기]");
        gtk_widget_add_css_class(dl, "retro-small-button");
        download_ctx_t *ctx = g_new0(download_ctx_t, 1);
        ctx->app = app;
        ctx->file = *f;
        g_signal_connect(dl, "clicked", G_CALLBACK(on_download_clicked), ctx);

        gtk_box_append(GTK_BOX(box), vb);
        gtk_box_append(GTK_BOX(box), dl);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        gtk_list_box_append(GTK_LIST_BOX(app->file_list), row);
    }
}

void rt_files_show_dialog(rt_app_t *app)
{
    if (!app) return;
    if (app->file_dialog) {
        gtk_window_present(GTK_WINDOW(app->file_dialog));
        char *title = g_strdup_printf("파일함 — #%s", app->current_room_name);
        if (app->file_dialog_title)
            gtk_label_set_text(GTK_LABEL(app->file_dialog_title), title);
        g_free(title);
        if (app->current_room > 0) {
            char rid[16];
            snprintf(rid, sizeof(rid), "%d", app->current_room);
            const char *fields[1] = {rid};
            rt_client_send_fields(app, RT_C2S_FILE_LIST, fields, 1);
        }
        return;
    }

    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "RetroTalk 파일함");
    gtk_window_set_default_size(GTK_WINDOW(win), 640, 440);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_widget_add_css_class(win, "retro-dialog");

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);

    char *title = g_strdup_printf("파일함 — #%s", app->current_room_name);
    app->file_dialog_title = gtk_label_new(title);
    gtk_widget_add_css_class(app->file_dialog_title, "retro-dialog-title");
    gtk_box_append(GTK_BOX(box), app->file_dialog_title);
    g_free(title);

    app->file_status = gtk_label_new("파일 목록을 불러오는 중...");
    gtk_widget_add_css_class(app->file_status, "retro-hint");
    gtk_widget_set_halign(app->file_status, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), app->file_status);

    app->file_list = gtk_list_box_new();
    GtkWidget *sw = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), app->file_list);
    gtk_widget_set_vexpand(sw, TRUE);
    gtk_box_append(GTK_BOX(box), sw);

    app->file_dialog = win;
    g_object_add_weak_pointer(G_OBJECT(win), (gpointer *)&app->file_dialog);
    g_object_add_weak_pointer(G_OBJECT(app->file_list), (gpointer *)&app->file_list);
    gtk_window_set_child(GTK_WINDOW(win), box);
    rebuild_file_dialog(app);
    gtk_window_present(GTK_WINDOW(win));

    if (app->current_room > 0) {
        char rid[16];
        snprintf(rid, sizeof(rid), "%d", app->current_room);
        const char *fields[1] = {rid};
        rt_client_send_fields(app, RT_C2S_FILE_LIST, fields, 1);
    } else if (app->file_status) {
        gtk_label_set_text(GTK_LABEL(app->file_status),
                           "채팅방을 먼저 선택하세요.");
    }
}

static void free_file(void *p)
{
    g_free(p);
}

void rt_files_clear_room(rt_app_t *app)
{
    g_list_free_full(app->files, free_file);
    app->files = NULL;
    if (app->file_status)
        gtk_label_set_text(GTK_LABEL(app->file_status), "파일 목록을 불러오는 중...");
    rebuild_file_dialog(app);
}

void rt_files_free_all(rt_app_t *app)
{
    if (!app || !app->transfers) return;
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, app->transfers);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        rt_transfer_t *t = value;
        atomic_store(&t->cancel, 1);
    }
    g_usleep(100 * 1000);
    g_hash_table_iter_init(&it, app->transfers);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        rt_transfer_t *t = value;
        if (t->fp) fclose(t->fp);
        pthread_mutex_destroy(&t->lock);
        g_free(t);
    }
    g_hash_table_remove_all(app->transfers);
}

static void on_file_list_parsed(rt_app_t *app, const rt_fields_t *f)
{
    int room_id = rt_fields_get_int(f, 0, 0);
    int n = rt_fields_get_int(f, 1, 0);
    GList *files = NULL;
    int idx = 2;
    for (int i = 0; i < n && idx + 5 < f->count; ++i) {
        rt_file_t *file = g_new0(rt_file_t, 1);
        file->room_id = room_id;
        file->id = rt_fields_get_int(f, idx++, 0);
        rt_strlcpy(file->name, rt_fields_get(f, idx++), sizeof(file->name));
        file->size = (uint64_t)rt_fields_get_ll(f, idx++, 0);
        rt_strlcpy(file->sha256, rt_fields_get(f, idx++), sizeof(file->sha256));
        rt_strlcpy(file->uploader_name, rt_fields_get(f, idx++),
                   sizeof(file->uploader_name));
        file->created_at = (time_t)rt_fields_get_ll(f, idx++, 0);
        files = g_list_append(files, file);
    }
    if (room_id == app->current_room) {
        g_list_free_full(app->files, free_file);
        app->files = files;
        if (app->file_status) {
            char buf[64];
            snprintf(buf, sizeof(buf), "%d개의 파일", n);
            gtk_label_set_text(GTK_LABEL(app->file_status), buf);
        }
        rebuild_file_dialog(app);
    } else {
        g_list_free_full(files, free_file);
    }
}

static rt_transfer_t *find_transfer(rt_app_t *app, uint32_t id)
{
    return g_hash_table_lookup(app->transfers, GUINT_TO_POINTER(id));
}

void rt_files_handle_frame(rt_app_t *app, uint8_t type,
                           uint8_t *payload, uint32_t len)
{
    if (type == RT_S2C_FILE_LIST) {
        rt_fields_t f;
        if (rt_fields_parse(payload, len, &f) == 0) {
            on_file_list_parsed(app, &f);
            rt_fields_free(&f);
        } else {
            g_free(payload);
        }
        return;
    }

    if (type == RT_S2C_FILE_CHUNK) {
        uint32_t id = 0;
        uint64_t offset = 0;
        const uint8_t *data = NULL;
        uint32_t data_len = 0;
        if (rt_parse_file_chunk(payload, len, &id, &offset, &data, &data_len) == 0) {
            rt_transfer_t *t = find_transfer(app, id);
            if (t && !t->is_upload && t->fp && t->active) {
                pthread_mutex_lock(&t->lock);
                uint64_t expect = t->done;
                pthread_mutex_unlock(&t->lock);
                if (offset == expect) {
                    if (fwrite(data, 1, data_len, t->fp) == data_len) {
                        pthread_mutex_lock(&t->lock);
                        t->done += data_len;
                        uint64_t done = t->done, total = t->total;
                        pthread_mutex_unlock(&t->lock);
                        gint64 now = g_get_monotonic_time();
                        if (now - t->last_update > 100 * G_TIME_SPAN_MILLISECOND) {
                            t->last_update = now;
                            rt_files_update_transfer(app, t->id, done, total, 0, NULL);
                        }
                    } else {
                        t->active = 0;
                        t->failed = 1;
                        rt_files_update_transfer(app, t->id, t->done, t->total, 2,
                                                 "파일 쓰기 실패");
                    }
                }
            }
        }
        g_free(payload);
        return;
    }

    rt_fields_t f;
    if (rt_fields_parse(payload, len, &f) != 0) {
        g_free(payload);
        return;
    }

    if (type == RT_S2C_FILE_UPLOAD_READY) {
        uint32_t id = (uint32_t)rt_fields_get_ll(&f, 0, 0);
        rt_transfer_t *t = find_transfer(app, id);
        if (t) rt_files_update_transfer(app, id, t->done, t->total, 0, "전송 중...");
    } else if (type == RT_S2C_FILE_PROGRESS) {
        /* 업로드 진행률은 클라이언트가 직접 계산한다. */
    } else if (type == RT_S2C_FILE_READY) {
        uint32_t id = (uint32_t)rt_fields_get_ll(&f, 0, 0);
        int file_id = rt_fields_get_int(&f, 1, 0);
        const char *name = rt_fields_get(&f, 2);
        uint64_t size = (uint64_t)rt_fields_get_ll(&f, 3, 0);
        const char *sha = rt_fields_get(&f, 4);
        uint64_t offset = (uint64_t)rt_fields_get_ll(&f, 5, 0);
        rt_transfer_t *t = find_transfer(app, id);
        if (t && !t->is_upload) {
            if (t->fp) {
                fclose(t->fp);
                t->fp = NULL;
            }
            FILE *fp = NULL;
            if (offset == 0) {
                fp = fopen(t->part_path, "wb");
            } else {
                fp = fopen(t->part_path, "r+b");
                if (fp) {
                    fseek(fp, 0, SEEK_END);
                    long sz = ftell(fp);
                    if (sz < 0 || (uint64_t)sz != offset) {
                        fclose(fp);
                        fp = NULL;
                    }
                }
            }
            if (!fp) {
                t->active = 0;
                t->failed = 1;
                rt_files_update_transfer(app, id, offset, size, 2,
                                         "이어받기 파일을 열 수 없음");
            } else {
                t->fp = fp;
                t->file_id = file_id;
                t->total = size;
                t->done = offset;
                t->offset = offset;
                t->active = 1;
                rt_strlcpy(t->sha256, sha, sizeof(t->sha256));
                rt_strlcpy(t->name, name, sizeof(t->name));
                rt_files_update_transfer(app, id, offset, size, 0,
                                         offset > 0 ? "이어받기 중..." : "다운로드 중...");
            }
        }
    } else if (type == RT_S2C_FILE_DONE) {
        uint32_t id = (uint32_t)rt_fields_get_ll(&f, 0, 0);
        rt_transfer_t *t = find_transfer(app, id);
        if (t) {
            if (t->is_upload) {
                t->active = 0;
                t->complete = 1;
                rt_files_update_transfer(app, id, t->done, t->total, 1,
                                         "업로드 완료");
            } else {
                if (t->fp) {
                    fclose(t->fp);
                    t->fp = NULL;
                }
                t->active = 0;
                char actual[RT_SHA256_HEX];
                int ok = (rt_sha256_file(t->part_path, actual) == 0) &&
                         (strcmp(actual, t->sha256) == 0);
                if (ok && rename(t->part_path, t->path) == 0) {
                    t->complete = 1;
                    char msg[PATH_MAX + 64];
                    snprintf(msg, sizeof(msg), "완료 — %s", t->path);
                    rt_files_update_transfer(app, id, t->total, t->total, 1, msg);
                } else {
                    t->failed = 1;
                    rt_files_update_transfer(app, id, t->done, t->total, 2,
                                             "체크섬 오류 — .part 파일 보존");
                }
            }
        }
    }

    rt_fields_free(&f);
}
