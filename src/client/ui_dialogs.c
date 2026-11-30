/*
 * RetroTalk - ui_dialogs.c
 * MOTD, 프로필, 방 만들기, 비밀번호, 멤버 목록, 이모티콘 팝오버.
 */
#include "client.h"

#include "util.h"

#include <stdio.h>
#include <string.h>

static GtkWidget *dlg_window(rt_app_t *app, const char *title, int w, int h)
{
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title);
    gtk_window_set_default_size(GTK_WINDOW(win), w, h);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_widget_add_css_class(win, "retro-dialog");
    return win;
}

static GtkWidget *dlg_root(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(box, 14);
    gtk_widget_set_margin_bottom(box, 14);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    return box;
}

void rt_ui_show_motd(rt_app_t *app)
{
    GtkWidget *win = dlg_window(app, "RetroTalk 95 — MOTD", 520, 320);
    GtkWidget *box = dlg_root();

    GtkWidget *title = gtk_label_new("*** RetroTalk 95 ***");
    gtk_widget_add_css_class(title, "retro-dialog-title");
    gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), title);

    const char *motd = app->motd[0] ? app->motd
        : "RetroNet에 오신 것을 환영합니다.\n/help 로 RetroBot을 불러 보세요.";
    GtkWidget *label = gtk_label_new(motd);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_selectable(GTK_LABEL(label), FALSE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_widget_set_vexpand(label, TRUE);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *ok = gtk_button_new_with_label("접속");
    gtk_widget_set_halign(ok, GTK_ALIGN_END);
    g_signal_connect_swapped(ok, "clicked", G_CALLBACK(gtk_window_destroy), win);
    gtk_box_append(GTK_BOX(box), ok);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

void rt_ui_show_about(rt_app_t *app)
{
    GtkWidget *dlg = gtk_about_dialog_new();
    gtk_about_dialog_set_program_name(GTK_ABOUT_DIALOG(dlg), "RetroTalk 95");
    gtk_about_dialog_set_version(GTK_ABOUT_DIALOG(dlg), RT_VERSION);
    gtk_about_dialog_set_comments(GTK_ABOUT_DIALOG(dlg),
        "90년대 감성의 LAN 메신저.\n"
        "GTK4 · TCP 소켓 · pthread · SQLite3 · OpenSSL\n\n"
        "오픈소스 프로젝트 (전공설계) 팀프로젝트");
    gtk_about_dialog_set_license_type(GTK_ABOUT_DIALOG(dlg), GTK_LICENSE_MIT_X11);
    gtk_about_dialog_set_website(GTK_ABOUT_DIALOG(dlg),
        "https://github.com/gong000000/-2.-GUI-");
    gtk_about_dialog_set_website_label(GTK_ABOUT_DIALOG(dlg), "GitHub 저장소");
    const char *authors[] = {
        "류동엽 (20223154) — 서버/프로토콜/파일 전송",
        "강동우 (20223080) — GTK 클라이언트/UI/테스트",
        NULL
    };
    gtk_about_dialog_set_authors(GTK_ABOUT_DIALOG(dlg), authors);
    gtk_about_dialog_set_logo_icon_name(GTK_ABOUT_DIALOG(dlg), "utilities-terminal");
    gtk_window_set_transient_for(GTK_WINDOW(dlg), GTK_WINDOW(app->window));
    gtk_window_present(GTK_WINDOW(dlg));
}

typedef struct {
    rt_app_t  *app;
    GtkWidget *win;
    GtkWidget *nick;
    GtkWidget *status;
    GtkWidget *avatar;
} profile_ctx_t;

static void on_profile_save(GtkWidget *w, gpointer data)
{
    (void)w;
    profile_ctx_t *ctx = data;
    const char *nick = gtk_editable_get_text(GTK_EDITABLE(ctx->nick));
    const char *status = gtk_editable_get_text(GTK_EDITABLE(ctx->status));
    const char *avatar = gtk_editable_get_text(GTK_EDITABLE(ctx->avatar));
    if (!*nick) {
        rt_ui_set_status(ctx->app, "닉네임을 입력하세요.");
        return;
    }
    if (!*avatar) avatar = "☺";
    const char *fields[3] = {nick, status, avatar};
    rt_client_send_fields(ctx->app, RT_C2S_PROFILE, fields, 3);
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

static void on_profile_cancel(GtkWidget *w, gpointer data)
{
    (void)w;
    profile_ctx_t *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

void rt_ui_show_profile(rt_app_t *app)
{
    profile_ctx_t *ctx = g_new0(profile_ctx_t, 1);
    ctx->app = app;
    ctx->win = dlg_window(app, "프로필 편집", 400, 300);
    GtkWidget *box = dlg_root();

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    GtkWidget *l1 = gtk_label_new("닉네임");
    gtk_label_set_xalign(GTK_LABEL(l1), 0.0f);
    GtkWidget *l2 = gtk_label_new("상태 메시지");
    gtk_label_set_xalign(GTK_LABEL(l2), 0.0f);
    GtkWidget *l3 = gtk_label_new("아바타 기호");
    gtk_label_set_xalign(GTK_LABEL(l3), 0.0f);

    ctx->nick = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(ctx->nick), RT_MAX_NICKNAME - 1);
    gtk_editable_set_text(GTK_EDITABLE(ctx->nick), app->nickname);
    ctx->status = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(ctx->status), RT_MAX_STATUS - 1);
    gtk_editable_set_text(GTK_EDITABLE(ctx->status), app->status);
    ctx->avatar = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(ctx->avatar), 4);
    gtk_editable_set_text(GTK_EDITABLE(ctx->avatar), app->avatar);

    gtk_grid_attach(GTK_GRID(grid), l1, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->nick, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l2, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->status, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l3, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->avatar, 1, 2, 1, 1);
    gtk_widget_set_hexpand(ctx->nick, TRUE);
    gtk_widget_set_hexpand(ctx->status, TRUE);
    gtk_box_append(GTK_BOX(box), grid);

    GtkWidget *hint = gtk_label_new("아바타는 ☺ ★ ☎ ♥ 같은 기호 1~2개를 권장합니다.");
    gtk_widget_add_css_class(hint, "retro-hint");
    gtk_box_append(GTK_BOX(box), hint);

    GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btns, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("취소");
    GtkWidget *save = gtk_button_new_with_label("저장");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_profile_cancel), ctx);
    g_signal_connect(save, "clicked", G_CALLBACK(on_profile_save), ctx);
    gtk_box_append(GTK_BOX(btns), cancel);
    gtk_box_append(GTK_BOX(btns), save);
    gtk_box_append(GTK_BOX(box), btns);

    gtk_window_set_child(GTK_WINDOW(ctx->win), box);
    gtk_window_present(GTK_WINDOW(ctx->win));
}

typedef struct {
    rt_app_t  *app;
    GtkWidget *win;
    GtkWidget *name;
    GtkWidget *topic;
    GtkWidget *private_check;
    GtkWidget *password;
} create_room_ctx_t;

static void on_private_toggled(GtkCheckButton *check, gpointer data)
{
    create_room_ctx_t *ctx = data;
    gboolean active = gtk_check_button_get_active(check);
    gtk_widget_set_sensitive(ctx->password, active);
}

static void on_create_room_go(GtkWidget *w, gpointer data)
{
    (void)w;
    create_room_ctx_t *ctx = data;
    const char *name = gtk_editable_get_text(GTK_EDITABLE(ctx->name));
    const char *topic = gtk_editable_get_text(GTK_EDITABLE(ctx->topic));
    const char *password = gtk_editable_get_text(GTK_EDITABLE(ctx->password));
    gboolean priv = gtk_check_button_get_active(GTK_CHECK_BUTTON(ctx->private_check));
    if (!*name) {
        rt_ui_set_status(ctx->app, "방 이름을 입력하세요.");
        return;
    }
    if (priv && strlen(password) < 4) {
        rt_ui_set_status(ctx->app, "비공개방 비밀번호는 4자 이상이어야 합니다.");
        return;
    }
    const char *fields[4] = {name, topic, priv ? "1" : "0", password};
    rt_client_send_fields(ctx->app, RT_C2S_ROOM_CREATE, fields, 4);
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

static void on_create_room_cancel(GtkWidget *w, gpointer data)
{
    (void)w;
    create_room_ctx_t *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

void rt_ui_show_create_room(rt_app_t *app)
{
    create_room_ctx_t *ctx = g_new0(create_room_ctx_t, 1);
    ctx->app = app;
    ctx->win = dlg_window(app, "새 채팅방", 440, 330);
    GtkWidget *box = dlg_root();

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    GtkWidget *l1 = gtk_label_new("방 이름");
    gtk_label_set_xalign(GTK_LABEL(l1), 0.0f);
    GtkWidget *l2 = gtk_label_new("주제");
    gtk_label_set_xalign(GTK_LABEL(l2), 0.0f);
    GtkWidget *l3 = gtk_label_new("비공개");
    gtk_label_set_xalign(GTK_LABEL(l3), 0.0f);
    GtkWidget *l4 = gtk_label_new("비밀번호");
    gtk_label_set_xalign(GTK_LABEL(l4), 0.0f);

    ctx->name = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->name), "예: 90년대게임방");
    gtk_entry_set_max_length(GTK_ENTRY(ctx->name), RT_MAX_ROOM_NAME - 1);
    ctx->topic = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->topic), "방 주제");
    gtk_entry_set_max_length(GTK_ENTRY(ctx->topic), RT_MAX_TOPIC - 1);
    ctx->private_check = gtk_check_button_new();
    ctx->password = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(ctx->password), FALSE);
    gtk_widget_set_sensitive(ctx->password, FALSE);

    gtk_grid_attach(GTK_GRID(grid), l1, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->name, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l2, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->topic, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l3, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->private_check, 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l4, 0, 3, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ctx->password, 1, 3, 1, 1);
    gtk_widget_set_hexpand(ctx->name, TRUE);
    gtk_widget_set_hexpand(ctx->topic, TRUE);
    gtk_widget_set_hexpand(ctx->password, TRUE);
    g_signal_connect(ctx->private_check, "toggled",
                     G_CALLBACK(on_private_toggled), ctx);
    gtk_box_append(GTK_BOX(box), grid);

    GtkWidget *hint = gtk_label_new("공개방은 누구나 입장할 수 있습니다. 비공개방은 비밀번호가 필요합니다.");
    gtk_label_set_wrap(GTK_LABEL(hint), TRUE);
    gtk_widget_add_css_class(hint, "retro-hint");
    gtk_box_append(GTK_BOX(box), hint);

    GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btns, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("취소");
    GtkWidget *create = gtk_button_new_with_label("방 만들기");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_create_room_cancel), ctx);
    g_signal_connect(create, "clicked", G_CALLBACK(on_create_room_go), ctx);
    gtk_box_append(GTK_BOX(btns), cancel);
    gtk_box_append(GTK_BOX(btns), create);
    gtk_box_append(GTK_BOX(box), btns);

    gtk_window_set_child(GTK_WINDOW(ctx->win), box);
    gtk_window_present(GTK_WINDOW(ctx->win));
    gtk_widget_grab_focus(ctx->name);
}

typedef struct {
    rt_app_t  *app;
    GtkWidget *win;
    GtkWidget *entry;
    int        room_id;
} room_pw_ctx_t;

static void on_room_pw_join(GtkWidget *w, gpointer data)
{
    (void)w;
    room_pw_ctx_t *ctx = data;
    const char *pw = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    char rid[16];
    snprintf(rid, sizeof(rid), "%d", ctx->room_id);
    const char *fields[2] = {rid, pw};
    rt_client_send_fields(ctx->app, RT_C2S_ROOM_JOIN, fields, 2);
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

static void on_room_pw_cancel(GtkWidget *w, gpointer data)
{
    (void)w;
    room_pw_ctx_t *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->win));
    g_free(ctx);
}

void rt_ui_ask_room_password(rt_app_t *app, int room_id, const char *name)
{
    room_pw_ctx_t *ctx = g_new0(room_pw_ctx_t, 1);
    ctx->app = app;
    ctx->room_id = room_id;
    ctx->win = dlg_window(app, "비공개 채팅방", 380, 200);
    GtkWidget *box = dlg_root();

    char *msg = g_strdup_printf("‘%s’ 방은 비밀번호가 필요합니다.", name);
    GtkWidget *label = gtk_label_new(msg);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_box_append(GTK_BOX(box), label);
    g_free(msg);

    ctx->entry = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(ctx->entry), FALSE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(ctx->entry), "방 비밀번호");
    g_signal_connect(ctx->entry, "activate", G_CALLBACK(on_room_pw_join), ctx);
    gtk_box_append(GTK_BOX(box), ctx->entry);

    GtkWidget *btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btns, GTK_ALIGN_END);
    GtkWidget *cancel = gtk_button_new_with_label("취소");
    GtkWidget *join = gtk_button_new_with_label("입장");
    g_signal_connect(cancel, "clicked", G_CALLBACK(on_room_pw_cancel), ctx);
    g_signal_connect(join, "clicked", G_CALLBACK(on_room_pw_join), ctx);
    gtk_box_append(GTK_BOX(btns), cancel);
    gtk_box_append(GTK_BOX(btns), join);
    gtk_box_append(GTK_BOX(box), btns);

    gtk_window_set_child(GTK_WINDOW(ctx->win), box);
    gtk_window_present(GTK_WINDOW(ctx->win));
    gtk_widget_grab_focus(ctx->entry);
}

void rt_ui_rebuild_members(rt_app_t *app)
{
    if (!app->members_dialog || !app->members_list) return;
    GtkWidget *list = app->members_list;
    GtkWidget *child = gtk_widget_get_first_child(list);
    while (child) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(GTK_LIST_BOX(list), child);
        child = next;
    }
    if (!app->room_users) {
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *l = gtk_label_new("멤버 정보를 불러오는 중...");
        gtk_widget_set_margin_top(l, 6);
        gtk_widget_set_margin_bottom(l, 6);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), l);
        gtk_list_box_append(GTK_LIST_BOX(list), row);
        return;
    }
    for (GList *it = app->room_users; it; it = it->next) {
        rt_user_t *u = it->data;
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_top(box, 4);
        gtk_widget_set_margin_bottom(box, 4);
        gtk_widget_set_margin_start(box, 6);
        gtk_widget_set_margin_end(box, 6);
        GtkWidget *av = gtk_label_new(u->avatar[0] ? u->avatar : "☺");
        gtk_widget_add_css_class(av, "retro-avatar-small");
        GtkWidget *vb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_set_hexpand(vb, TRUE);
        GtkWidget *nick = gtk_label_new(u->nickname);
        gtk_label_set_xalign(GTK_LABEL(nick), 0.0f);
        GtkWidget *st = gtk_label_new(u->status);
        gtk_label_set_xalign(GTK_LABEL(st), 0.0f);
        gtk_widget_add_css_class(st, "retro-user-status");
        gtk_box_append(GTK_BOX(vb), nick);
        gtk_box_append(GTK_BOX(vb), st);
        GtkWidget *dot = gtk_label_new(u->online ? "●" : "○");
        gtk_widget_add_css_class(dot, u->online ? "retro-online" : "retro-offline");
        gtk_box_append(GTK_BOX(box), av);
        gtk_box_append(GTK_BOX(box), vb);
        gtk_box_append(GTK_BOX(box), dot);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        gtk_list_box_append(GTK_LIST_BOX(list), row);
    }
}

void rt_ui_show_members(rt_app_t *app)
{
    if (app->members_dialog) {
        gtk_window_present(GTK_WINDOW(app->members_dialog));
        if (app->current_room > 0) {
            char rid[16];
            snprintf(rid, sizeof(rid), "%d", app->current_room);
            const char *fields[1] = {rid};
            rt_client_send_fields(app, RT_C2S_ROOM_USERS, fields, 1);
        }
        return;
    }

    GtkWidget *win = dlg_window(app, "채팅방 멤버", 360, 420);
    gtk_window_set_modal(GTK_WINDOW(win), FALSE);
    GtkWidget *box = dlg_root();

    char *title = g_strdup_printf("#%s 멤버", app->current_room_name);
    GtkWidget *label = gtk_label_new(title);
    gtk_widget_add_css_class(label, "retro-dialog-title");
    gtk_box_append(GTK_BOX(box), label);
    g_free(title);

    app->members_list = gtk_list_box_new();
    GtkWidget *sw = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), app->members_list);
    gtk_widget_set_vexpand(sw, TRUE);
    gtk_box_append(GTK_BOX(box), sw);

    app->members_dialog = win;
    g_object_add_weak_pointer(G_OBJECT(win), (gpointer *)&app->members_dialog);
    gtk_window_set_child(GTK_WINDOW(win), box);
    rt_ui_rebuild_members(app);
    gtk_window_present(GTK_WINDOW(win));

    if (app->current_room > 0) {
        char rid[16];
        snprintf(rid, sizeof(rid), "%d", app->current_room);
        const char *fields[1] = {rid};
        rt_client_send_fields(app, RT_C2S_ROOM_USERS, fields, 1);
    }
}

void rt_ui_insert_emoticon(GtkWidget *entry, const char *symbol)
{
    if (!entry || !symbol) return;
    GtkEditable *ed = GTK_EDITABLE(entry);
    int pos = gtk_editable_get_position(ed);
    gtk_editable_insert_text(ed, symbol, -1, &pos);
    gtk_editable_set_position(ed, pos);
    gtk_widget_grab_focus(entry);
}

typedef struct {
    GtkWidget *entry;
    GtkWidget *popover;
    const char *symbol;
} emote_ctx_t;

static void on_emote_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    emote_ctx_t *ctx = data;
    rt_ui_insert_emoticon(ctx->entry, ctx->symbol);
    if (ctx->popover) gtk_popover_popdown(GTK_POPOVER(ctx->popover));
    g_free(ctx);
}

GtkWidget *rt_ui_emoticon_popover(GtkWidget *entry)
{
    GtkWidget *pop = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);

    GtkWidget *title = gtk_label_new("Retro emoticons");
    gtk_widget_add_css_class(title, "retro-dialog-title");
    gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), title);

    static const char *symbols[] = {
        "☺", "☻", "♥", "★", "☆", "☎", "✉", "☂",
        "☀", "☁", "⚡", "☕", "☠", "♪", "♫", "☯"
    };
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 4);
    for (int i = 0; i < 16; ++i) {
        GtkWidget *b = gtk_button_new_with_label(symbols[i]);
        gtk_widget_set_size_request(b, 42, 36);
        emote_ctx_t *ctx = g_new0(emote_ctx_t, 1);
        ctx->entry = entry;
        ctx->popover = pop;
        ctx->symbol = symbols[i];
        g_signal_connect(b, "clicked", G_CALLBACK(on_emote_clicked), ctx);
        gtk_grid_attach(GTK_GRID(grid), b, i % 4, i / 4, 1, 1);
    }
    gtk_box_append(GTK_BOX(box), grid);

    gtk_popover_set_autohide(GTK_POPOVER(pop), TRUE);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    return pop;
}
