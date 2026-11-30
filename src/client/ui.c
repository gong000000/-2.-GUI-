/*
 * RetroTalk - ui.c
 * GTK4 화면 구성, 로그인/접속, 이벤트 디스패치.
 */
#include "client.h"

#include "util.h"

#include <gdk/gdkkeysyms.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static GtkWidget *mk_label(const char *text, const char *css)
{
    GtkWidget *l = gtk_label_new(text ? text : "");
    gtk_label_set_xalign(GTK_LABEL(l), 0.0f);
    if (css) gtk_widget_add_css_class(l, css);
    return l;
}

static GtkWidget *mk_button(const char *text, const char *css,
                            GCallback cb, gpointer data)
{
    GtkWidget *b = gtk_button_new_with_label(text);
    gtk_widget_add_css_class(b, "retro-button");
    if (css) gtk_widget_add_css_class(b, css);
    if (cb) g_signal_connect(b, "clicked", cb, data);
    return b;
}

static GtkWidget *mk_frame(const char *title, GtkWidget *child)
{
    GtkWidget *f = gtk_frame_new(title);
    gtk_frame_set_child(GTK_FRAME(f), child);
    gtk_widget_add_css_class(f, "retro-frame");
    return f;
}

static GtkWidget *mk_scrolled(GtkWidget *child, int height)
{
    GtkWidget *sw = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), child);
    gtk_widget_set_vexpand(sw, TRUE);
    if (height > 0) gtk_widget_set_size_request(sw, -1, height);
    return sw;
}

static GtkWidget *mk_entry(const char *placeholder, int width)
{
    GtkWidget *e = gtk_entry_new();
    gtk_widget_add_css_class(e, "retro-entry");
    if (placeholder) gtk_entry_set_placeholder_text(GTK_ENTRY(e), placeholder);
    if (width > 0) gtk_widget_set_size_request(e, width, -1);
    return e;
}

void rt_ui_set_login_busy(rt_app_t *app, int busy, const char *status)
{
    if (!app) return;
    if (app->login_button)
        gtk_widget_set_sensitive(app->login_button, !busy);
    if (app->login_register_button)
        gtk_widget_set_sensitive(app->login_register_button, !busy);
    if (app->reg_button)
        gtk_widget_set_sensitive(app->reg_button, !busy);
    if (app->reg_back_button)
        gtk_widget_set_sensitive(app->reg_back_button, !busy);
    if (app->login_spinner) {
        if (busy) {
            gtk_widget_set_visible(app->login_spinner, TRUE);
            gtk_spinner_start(GTK_SPINNER(app->login_spinner));
        } else {
            gtk_spinner_stop(GTK_SPINNER(app->login_spinner));
            gtk_widget_set_visible(app->login_spinner, FALSE);
        }
    }
    if (status && app->login_status) {
        gtk_label_set_text(GTK_LABEL(app->login_status), status);
    }
}

void rt_ui_set_status(rt_app_t *app, const char *fmt, ...)
{
    if (!app || !app->status_label || !fmt) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(app->status_label), buf);
}

void rt_ui_show_message(rt_app_t *app, const char *title, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), title ? title : "RetroTalk");
    gtk_window_set_default_size(GTK_WINDOW(win), 460, 220);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_widget_add_css_class(win, "retro-dialog");

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_top(box, 16);
    gtk_widget_set_margin_bottom(box, 16);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);

    GtkWidget *label = gtk_label_new(buf);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_widget_set_vexpand(label, TRUE);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *ok = gtk_button_new_with_label("확인");
    gtk_widget_set_halign(ok, GTK_ALIGN_END);
    g_signal_connect_swapped(ok, "clicked", G_CALLBACK(gtk_window_destroy), win);
    gtk_box_append(GTK_BOX(box), ok);

    gtk_window_set_child(GTK_WINDOW(win), box);
    gtk_window_present(GTK_WINDOW(win));
}

void rt_ui_show_error(rt_app_t *app, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    rt_ui_show_message(app, "RetroTalk 오류", "%s", buf);
}

void rt_ui_back_to_login(rt_app_t *app, const char *reason)
{
    if (!app) return;
    rt_client_disconnect(app);
    atomic_store(&app->connecting, 0);
    rt_ui_set_login_busy(app, 0, reason ? reason : "RetroNet에 접속하지 않았습니다.");
    app->current_room = 0;
    app->current_room_name[0] = '\0';
    app->current_room_topic[0] = '\0';
    app->current_room_members = 0;
    app->last_message_id = 0;
    if (app->stack)
        gtk_stack_set_visible_child_name(GTK_STACK(app->stack), "login");
    if (app->login_stack)
        gtk_stack_set_visible_child_name(GTK_STACK(app->login_stack), "login");
    if (app->window)
        gtk_window_set_title(GTK_WINDOW(app->window), "RetroTalk 95");
    if (app->header_title)
        gtk_label_set_text(GTK_LABEL(app->header_title), "RetroTalk 95");
    rt_ui_set_status(app, "RetroNet에 접속하지 않음");
}

static void do_auth(rt_app_t *app, int is_register)
{
    const char *username;
    const char *password;
    const char *nickname = "";

    if (is_register) {
        username = gtk_editable_get_text(GTK_EDITABLE(app->reg_user));
        password = gtk_editable_get_text(GTK_EDITABLE(app->reg_pass));
        const char *pass2 = gtk_editable_get_text(GTK_EDITABLE(app->reg_pass2));
        nickname = gtk_editable_get_text(GTK_EDITABLE(app->reg_nick));
        if (!*username || !*password || !*nickname) {
            rt_ui_set_login_busy(app, 0, "모든 항목을 입력하세요.");
            return;
        }
        if (strcmp(password, pass2) != 0) {
            rt_ui_set_login_busy(app, 0, "비밀번호 확인이 일치하지 않습니다.");
            return;
        }
    } else {
        username = gtk_editable_get_text(GTK_EDITABLE(app->login_user));
        password = gtk_editable_get_text(GTK_EDITABLE(app->login_pass));
        if (!*username || !*password) {
            rt_ui_set_login_busy(app, 0, "아이디와 비밀번호를 입력하세요.");
            return;
        }
    }

    const char *server = gtk_editable_get_text(GTK_EDITABLE(app->login_server));
    int port = rt_parse_int(gtk_editable_get_text(GTK_EDITABLE(app->login_port)),
                            RT_DEFAULT_PORT);
    if (!*server) {
        rt_ui_set_login_busy(app, 0, "서버 주소를 입력하세요.");
        return;
    }
    if (port < 1 || port > 65535) {
        rt_ui_set_login_busy(app, 0, "포트 번호가 올바르지 않습니다.");
        return;
    }

    rt_auth_req_t *req = g_new0(rt_auth_req_t, 1);
    req->app = app;
    req->port = port;
    req->is_register = is_register;
    g_strlcpy(req->host, server, sizeof(req->host));
    g_strlcpy(req->username, username, sizeof(req->username));
    g_strlcpy(req->password, password, sizeof(req->password));
    g_strlcpy(req->nickname, nickname, sizeof(req->nickname));

    rt_strlcpy(app->server, server, sizeof(app->server));
    app->port = port;
    rt_strlcpy(app->username, username, sizeof(app->username));
    rt_settings_save(app);

    rt_ui_set_login_busy(app, 1, is_register
                         ? "RetroNet에 회원가입 중... 삐-삐-삐-"
                         : "RetroNet에 전화 접속 중... 삐-삐-삐-");
    rt_ui_set_status(app, "Dialing %s:%d ...", server, port);
    rt_net_connect_async(app, req);
}

static void on_do_login(GtkWidget *w, gpointer data)
{
    (void)w;
    do_auth(data, 0);
}

static void on_do_register(GtkWidget *w, gpointer data)
{
    (void)w;
    do_auth(data, 1);
}

static void on_show_register(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    gtk_stack_set_visible_child_name(GTK_STACK(app->login_stack), "register");
    rt_ui_set_login_busy(app, 0, "새 계정을 만들고 RetroNet에 접속하세요.");
}

static void on_show_login(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    gtk_stack_set_visible_child_name(GTK_STACK(app->login_stack), "login");
    rt_ui_set_login_busy(app, 0, "아이디와 비밀번호를 입력하세요.");
}

static void on_send(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    if (!atomic_load(&app->connected) || app->current_room <= 0) {
        rt_ui_set_status(app, "채팅방에 입장한 뒤 메시지를 보낼 수 있습니다.");
        return;
    }
    const char *text = gtk_editable_get_text(GTK_EDITABLE(app->input));
    if (!text || !*text) return;
    char room[16];
    snprintf(room, sizeof(room), "%d", app->current_room);
    const char *fields[2] = {room, text};
    if (rt_client_send_fields(app, RT_C2S_CHAT, fields, 2) != 0) {
        rt_ui_set_status(app, "메시지를 보내지 못했습니다.");
        return;
    }
    gtk_editable_set_text(GTK_EDITABLE(app->input), "");
}

static void on_input_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    rt_app_t *app = data;
    if (!atomic_load(&app->connected) || app->current_room <= 0) return;
    gint64 now = g_get_monotonic_time();
    if (now - app->last_typing < 2 * G_TIME_SPAN_SECOND) return;
    app->last_typing = now;
    char room[16];
    snprintf(room, sizeof(room), "%d", app->current_room);
    const char *fields[1] = {room};
    rt_client_send_fields(app, RT_C2S_TYPING, fields, 1);
}

static void on_nudge(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    if (!atomic_load(&app->connected) || app->current_room <= 0) return;
    char room[16];
    snprintf(room, sizeof(room), "%d", app->current_room);
    const char *fields[1] = {room};
    rt_client_send_fields(app, RT_C2S_NUDGE, fields, 1);
}

static void on_file_opened(GObject *source, GAsyncResult *res, gpointer data)
{
    rt_app_t *app = data;
    GError *error = NULL;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), res, &error);
    if (file) {
        char *path = g_file_get_path(file);
        if (path) {
            rt_files_start_upload(app, path);
            g_free(path);
        }
        g_object_unref(file);
    } else if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        rt_ui_show_error(app, "파일 선택 오류: %s", error->message);
    }
    g_clear_error(&error);
    g_object_unref(source);
}

static void on_file(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    if (!atomic_load(&app->connected) || app->current_room <= 0) {
        rt_ui_set_status(app, "채팅방에 입장한 뒤 파일을 보낼 수 있습니다.");
        return;
    }
    GtkFileDialog *dlg = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dlg, "보낼 파일 선택");
    gtk_file_dialog_set_accept_label(dlg, "열기");
    gtk_file_dialog_open(dlg, GTK_WINDOW(app->window), NULL,
                         on_file_opened, app);
}

static void on_emoticon(GtkWidget *w, gpointer data)
{
    rt_app_t *app = data;
    GtkWidget *pop = g_object_get_data(G_OBJECT(w), "emote-popover");
    if (!pop) {
        pop = rt_ui_emoticon_popover(app->input);
        gtk_widget_set_parent(pop, w);
        g_object_set_data(G_OBJECT(w), "emote-popover", pop);
    }
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void on_theme(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_theme_cycle(data);
}

static void on_motd(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_ui_show_motd(data);
}

static void on_about(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_ui_show_about(data);
}

static void on_profile(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_ui_show_profile(data);
}

static void on_logout(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    if (atomic_load(&app->connected)) {
        rt_client_send_fields(app, RT_C2S_LOGOUT, NULL, 0);
    }
    rt_ui_back_to_login(app, "로그아웃했습니다.");
}

static void on_room_activated(GtkListBox *box, GtkListBoxRow *row, gpointer data)
{
    (void)box;
    rt_app_t *app = data;
    int room_id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "room_id"));
    if (room_id <= 0) return;
    rt_room_t *found = NULL;
    for (GList *it = app->rooms; it; it = it->next) {
        rt_room_t *r = it->data;
        if (r->id == room_id) { found = r; break; }
    }
    if (!found) return;
    if (found->is_private && !found->is_member) {
        rt_ui_ask_room_password(app, room_id, found->name);
        return;
    }
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", room_id);
    const char *fields[2] = {buf, ""};
    rt_client_send_fields(app, RT_C2S_ROOM_JOIN, fields, 2);
    rt_ui_set_status(app, "#%s 채팅방에 입장하는 중...", found->name);
}

static void on_user_activated(GtkListBox *box, GtkListBoxRow *row, gpointer data)
{
    (void)box;
    rt_app_t *app = data;
    const char *username = g_object_get_data(G_OBJECT(row), "username");
    if (!username) return;
    char buf[RT_MAX_USERNAME + 8];
    snprintf(buf, sizeof(buf), "/w %s ", username);
    gtk_editable_set_text(GTK_EDITABLE(app->input), buf);
    gtk_editable_set_position(GTK_EDITABLE(app->input), -1);
    gtk_widget_grab_focus(app->input);
}

static void on_create_room(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_ui_show_create_room(data);
}

static void on_members(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_ui_show_members(data);
}

static void on_files(GtkWidget *w, gpointer data)
{
    (void)w;
    rt_files_show_dialog(data);
}

static gboolean clock_tick(gpointer data)
{
    rt_app_t *app = data;
    if (!app->window) return G_SOURCE_REMOVE;
    char buf[64];
    rt_format_time(time(NULL), buf, sizeof(buf));
    if (app->clock_label) gtk_label_set_text(GTK_LABEL(app->clock_label), buf);

    gint64 now = g_get_monotonic_time();
    if (app->typing_until > 0 && now > app->typing_until) {
        app->typing_until = 0;
        if (app->typing_label) gtk_label_set_text(GTK_LABEL(app->typing_label), "");
    }
    if (atomic_load(&app->connected) && now - app->last_ping > 25 * G_TIME_SPAN_SECOND) {
        app->last_ping = now;
        rt_client_send_fields(app, RT_C2S_PING, NULL, 0);
    }
    return G_SOURCE_CONTINUE;
}

static gboolean remove_nudge(gpointer data)
{
    rt_app_t *app = data;
    if (app->chat_box) gtk_widget_remove_css_class(app->chat_box, "nudge-flash");
    if (app->chat_view) gtk_widget_remove_css_class(app->chat_view, "nudge-flash");
    return G_SOURCE_REMOVE;
}

void rt_ui_flash_nudge(rt_app_t *app)
{
    if (app->chat_box) {
        gtk_widget_add_css_class(app->chat_box, "nudge-flash");
        g_timeout_add(600, remove_nudge, app);
    }
    if (app->chat_view) gtk_widget_add_css_class(app->chat_view, "nudge-flash");
    if (app->sound) {
        GdkDisplay *d = gdk_display_get_default();
        if (d) gdk_display_beep(d);
    }
}

static GtkWidget *build_login_page(rt_app_t *app)
{
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_halign(outer, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(outer, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(outer, "retro-login-bg");

    GtkWidget *title = mk_label("RetroTalk 95", "retro-title");
    gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(outer), title);

    GtkWidget *sub = mk_label("90년대 감성 LAN 메신저 · RetroNet", "retro-subtitle");
    gtk_widget_set_halign(sub, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(outer), sub);

    GtkWidget *inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(inner, 16);
    gtk_widget_set_margin_bottom(inner, 16);
    gtk_widget_set_margin_start(inner, 20);
    gtk_widget_set_margin_end(inner, 20);

    app->login_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(app->login_stack),
                                  GTK_STACK_TRANSITION_TYPE_NONE);

    /* ---- login form ---- */
    GtkWidget *login_form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);

    GtkWidget *l_server = mk_label("서버", "retro-form-label");
    GtkWidget *l_port = mk_label("포트", "retro-form-label");
    GtkWidget *l_user = mk_label("아이디", "retro-form-label");
    GtkWidget *l_pass = mk_label("비밀번호", "retro-form-label");
    app->login_server = mk_entry("127.0.0.1", 210);
    app->login_port = mk_entry("9090", 70);
    app->login_user = mk_entry("아이디", 210);
    app->login_pass = mk_entry("비밀번호", 210);
    gtk_entry_set_visibility(GTK_ENTRY(app->login_pass), FALSE);
    gtk_entry_set_max_length(GTK_ENTRY(app->login_user), RT_MAX_USERNAME - 1);
    gtk_entry_set_max_length(GTK_ENTRY(app->login_pass), 64);
    gtk_editable_set_text(GTK_EDITABLE(app->login_server), app->server);
    char portbuf[16];
    snprintf(portbuf, sizeof(portbuf), "%d", app->port);
    gtk_editable_set_text(GTK_EDITABLE(app->login_port), portbuf);
    gtk_editable_set_text(GTK_EDITABLE(app->login_user), app->username);

    gtk_grid_attach(GTK_GRID(grid), l_server, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), app->login_server, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l_port, 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), app->login_port, 3, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), l_user, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), app->login_user, 1, 1, 3, 1);
    gtk_grid_attach(GTK_GRID(grid), l_pass, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), app->login_pass, 1, 2, 3, 1);
    gtk_box_append(GTK_BOX(login_form), grid);

    GtkWidget *login_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(login_btns, GTK_ALIGN_END);
    app->login_button = mk_button("[ RetroNet 접속 ]", "retro-button-primary",
                                  G_CALLBACK(on_do_login), app);
    app->login_register_button = mk_button("[ 회원가입 ]", "retro-button",
                                           G_CALLBACK(on_show_register), app);
    gtk_box_append(GTK_BOX(login_btns), app->login_register_button);
    gtk_box_append(GTK_BOX(login_btns), app->login_button);
    gtk_box_append(GTK_BOX(login_form), login_btns);
    g_signal_connect(app->login_pass, "activate", G_CALLBACK(on_do_login), app);
    g_signal_connect(app->login_user, "activate", G_CALLBACK(on_do_login), app);

    /* ---- register form ---- */
    GtkWidget *reg_form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *rgrid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(rgrid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(rgrid), 8);
    GtkWidget *rl_user = mk_label("아이디", "retro-form-label");
    GtkWidget *rl_pass = mk_label("비밀번호", "retro-form-label");
    GtkWidget *rl_pass2 = mk_label("비밀번호 확인", "retro-form-label");
    GtkWidget *rl_nick = mk_label("닉네임", "retro-form-label");
    app->reg_user = mk_entry("3~31자 영문/숫자", 260);
    app->reg_pass = mk_entry("4~64자", 260);
    app->reg_pass2 = mk_entry("한 번 더", 260);
    app->reg_nick = mk_entry("채팅에 표시될 이름", 260);
    gtk_entry_set_visibility(GTK_ENTRY(app->reg_pass), FALSE);
    gtk_entry_set_visibility(GTK_ENTRY(app->reg_pass2), FALSE);
    gtk_entry_set_max_length(GTK_ENTRY(app->reg_user), RT_MAX_USERNAME - 1);
    gtk_entry_set_max_length(GTK_ENTRY(app->reg_nick), RT_MAX_NICKNAME - 1);
    gtk_grid_attach(GTK_GRID(rgrid), rl_user, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), app->reg_user, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), rl_pass, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), app->reg_pass, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), rl_pass2, 0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), app->reg_pass2, 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), rl_nick, 0, 3, 1, 1);
    gtk_grid_attach(GTK_GRID(rgrid), app->reg_nick, 1, 3, 1, 1);
    gtk_box_append(GTK_BOX(reg_form), rgrid);

    GtkWidget *reg_btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(reg_btns, GTK_ALIGN_END);
    app->reg_back_button = mk_button("[ 뒤로 ]", "retro-button",
                                     G_CALLBACK(on_show_login), app);
    app->reg_button = mk_button("[ 가입하고 접속 ]", "retro-button-primary",
                                G_CALLBACK(on_do_register), app);
    gtk_box_append(GTK_BOX(reg_btns), app->reg_back_button);
    gtk_box_append(GTK_BOX(reg_btns), app->reg_button);
    gtk_box_append(GTK_BOX(reg_form), reg_btns);
    g_signal_connect(app->reg_pass2, "activate", G_CALLBACK(on_do_register), app);

    gtk_stack_add_named(GTK_STACK(app->login_stack), login_form, "login");
    gtk_stack_add_named(GTK_STACK(app->login_stack), reg_form, "register");
    gtk_box_append(GTK_BOX(inner), app->login_stack);

    GtkWidget *status_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->login_spinner = gtk_spinner_new();
    gtk_widget_set_visible(app->login_spinner, FALSE);
    app->login_status = mk_label("아이디와 비밀번호를 입력하세요.", "retro-login-status");
    gtk_label_set_wrap(GTK_LABEL(app->login_status), TRUE);
    gtk_widget_set_hexpand(app->login_status, TRUE);
    gtk_box_append(GTK_BOX(status_row), app->login_spinner);
    gtk_box_append(GTK_BOX(status_row), app->login_status);
    gtk_box_append(GTK_BOX(inner), status_row);

    GtkWidget *frame = mk_frame("RetroNet 접속", inner);
    gtk_widget_set_size_request(frame, 500, -1);
    gtk_box_append(GTK_BOX(outer), frame);

    GtkWidget *footer = mk_label("© 1995-2026 RetroNet · 56k ready · GTK4", "retro-footer");
    gtk_widget_set_halign(footer, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(outer), footer);

    return outer;
}

static GtkWidget *build_sidebar(rt_app_t *app)
{
    GtkWidget *side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_top(side, 6);
    gtk_widget_set_margin_bottom(side, 6);
    gtk_widget_set_margin_start(side, 6);
    gtk_widget_set_margin_end(side, 6);
    gtk_widget_set_size_request(side, 260, -1);
    gtk_widget_add_css_class(side, "retro-sidebar");

    /* profile */
    GtkWidget *profile = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->profile_avatar = mk_label("☺", "retro-avatar");
    GtkWidget *pbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    app->profile_nick = mk_label("(미접속)", "retro-profile-nick");
    app->profile_status = mk_label("RetroNet에 접속하세요.", "retro-profile-status");
    gtk_label_set_ellipsize(GTK_LABEL(app->profile_status), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(pbox), app->profile_nick);
    gtk_box_append(GTK_BOX(pbox), app->profile_status);
    gtk_widget_set_hexpand(pbox, TRUE);
    gtk_box_append(GTK_BOX(profile), app->profile_avatar);
    gtk_box_append(GTK_BOX(profile), pbox);
    GtkWidget *edit = mk_button("[편집]", "retro-small-button",
                                G_CALLBACK(on_profile), app);
    gtk_box_append(GTK_BOX(profile), edit);
    gtk_box_append(GTK_BOX(side), mk_frame("내 프로필", profile));

    /* rooms */
    GtkWidget *rooms_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *rooms_head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *rooms_label = mk_label("채팅방", "retro-section-title");
    gtk_widget_set_hexpand(rooms_label, TRUE);
    GtkWidget *add_room = mk_button("[+ 방]", "retro-small-button",
                                    G_CALLBACK(on_create_room), app);
    gtk_box_append(GTK_BOX(rooms_head), rooms_label);
    gtk_box_append(GTK_BOX(rooms_head), add_room);
    gtk_box_append(GTK_BOX(rooms_box), rooms_head);
    app->room_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->room_list), GTK_SELECTION_SINGLE);
    g_signal_connect(app->room_list, "row-activated",
                     G_CALLBACK(on_room_activated), app);
    gtk_box_append(GTK_BOX(rooms_box), mk_scrolled(app->room_list, 0));
    GtkWidget *rooms_frame = mk_frame(NULL, rooms_box);
    gtk_widget_set_vexpand(rooms_frame, TRUE);
    gtk_box_append(GTK_BOX(side), rooms_frame);

    /* users */
    GtkWidget *users_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *users_label = mk_label("접속자", "retro-section-title");
    gtk_box_append(GTK_BOX(users_box), users_label);
    app->user_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->user_list), GTK_SELECTION_SINGLE);
    g_signal_connect(app->user_list, "row-activated",
                     G_CALLBACK(on_user_activated), app);
    gtk_box_append(GTK_BOX(users_box), mk_scrolled(app->user_list, 0));
    GtkWidget *users_frame = mk_frame(NULL, users_box);
    gtk_widget_set_vexpand(users_frame, TRUE);
    gtk_box_append(GTK_BOX(side), users_frame);

    return side;
}

static GtkWidget *build_chat_area(rt_app_t *app)
{
    GtkWidget *area = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(area, "retro-chat-box");
    app->chat_box = area;

    GtkWidget *roombar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(roombar, 8);
    gtk_widget_set_margin_bottom(roombar, 4);
    gtk_widget_set_margin_start(roombar, 10);
    gtk_widget_set_margin_end(roombar, 10);
    gtk_widget_add_css_class(roombar, "retro-roombar");

    app->room_title = mk_label("# 채팅방", "retro-room-title");
    app->room_topic = mk_label("채팅방을 선택하세요.", "retro-room-topic");
    gtk_label_set_ellipsize(GTK_LABEL(app->room_topic), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(app->room_topic, TRUE);
    app->room_count = mk_label("0명", "retro-room-count");
    GtkWidget *members_btn = mk_button("[멤버]", "retro-small-button",
                                       G_CALLBACK(on_members), app);
    GtkWidget *files_btn = mk_button("[파일함]", "retro-small-button",
                                     G_CALLBACK(on_files), app);
    gtk_box_append(GTK_BOX(roombar), app->room_title);
    gtk_box_append(GTK_BOX(roombar), app->room_topic);
    gtk_box_append(GTK_BOX(roombar), app->room_count);
    gtk_box_append(GTK_BOX(roombar), members_btn);
    gtk_box_append(GTK_BOX(roombar), files_btn);
    gtk_box_append(GTK_BOX(area), roombar);

    app->read_label = mk_label("", "retro-read-label");
    gtk_widget_set_margin_start(app->read_label, 12);
    gtk_box_append(GTK_BOX(area), app->read_label);

    app->chat_view = gtk_text_view_new();
    app->chat_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app->chat_view));
    gtk_text_view_set_editable(GTK_TEXT_VIEW(app->chat_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(app->chat_view), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(app->chat_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(app->chat_view), 8);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(app->chat_view), 8);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(app->chat_view), 10);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(app->chat_view), 10);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(app->chat_view), TRUE);
    gtk_widget_add_css_class(app->chat_view, "retro-chat");
    GtkWidget *chat_scroll = mk_scrolled(app->chat_view, 0);
    gtk_box_append(GTK_BOX(area), chat_scroll);

    app->tag_time = gtk_text_buffer_create_tag(app->chat_buffer, "rt-time",
        "foreground", "#666666", "size-points", 9.0, NULL);
    app->tag_nick = gtk_text_buffer_create_tag(app->chat_buffer, "rt-nick",
        "foreground", "#000080", "weight", PANGO_WEIGHT_BOLD, NULL);
    app->tag_text = gtk_text_buffer_create_tag(app->chat_buffer, "rt-text",
        "foreground", "#111111", NULL);
    app->tag_system = gtk_text_buffer_create_tag(app->chat_buffer, "rt-system",
        "foreground", "#006060", "style", PANGO_STYLE_ITALIC, NULL);
    app->tag_dm = gtk_text_buffer_create_tag(app->chat_buffer, "rt-dm",
        "foreground", "#800080", NULL);
    app->tag_file = gtk_text_buffer_create_tag(app->chat_buffer, "rt-file",
        "foreground", "#0000a0", "weight", PANGO_WEIGHT_BOLD, NULL);
    app->tag_emote = gtk_text_buffer_create_tag(app->chat_buffer, "rt-emote",
        "foreground", "#8b4513", "style", PANGO_STYLE_ITALIC, NULL);

    GtkTextIter end;
    gtk_text_buffer_get_end_iter(app->chat_buffer, &end);
    gtk_text_buffer_create_mark(app->chat_buffer, "rt-end", &end, FALSE);

    app->typing_label = mk_label("", "retro-typing");
    gtk_widget_set_margin_start(app->typing_label, 12);
    gtk_box_append(GTK_BOX(area), app->typing_label);

    GtkWidget *input_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_top(input_row, 4);
    gtk_widget_set_margin_bottom(input_row, 6);
    gtk_widget_set_margin_start(input_row, 8);
    gtk_widget_set_margin_end(input_row, 8);
    gtk_widget_add_css_class(input_row, "retro-input-row");

    app->input = mk_entry("메시지를 입력하세요... (Enter 전송, /help)", 0);
    gtk_entry_set_max_length(GTK_ENTRY(app->input), RT_MAX_TEXT - 1);
    gtk_widget_set_hexpand(app->input, TRUE);
    g_signal_connect(app->input, "activate", G_CALLBACK(on_send), app);
    g_signal_connect(app->input, "changed", G_CALLBACK(on_input_changed), app);
    GtkWidget *emoji = mk_button("[☺]", "retro-small-button",
                                 G_CALLBACK(on_emoticon), app);
    GtkWidget *nudge = mk_button("[!]", "retro-small-button",
                                 G_CALLBACK(on_nudge), app);
    GtkWidget *file = mk_button("[FILE]", "retro-small-button",
                                G_CALLBACK(on_file), app);
    GtkWidget *send = mk_button("[전송]", "retro-button-primary",
                                G_CALLBACK(on_send), app);
    gtk_widget_set_tooltip_text(emoji, "이모티콘");
    gtk_widget_set_tooltip_text(nudge, "넛지 (상대 화면을 흔들어요)");
    gtk_widget_set_tooltip_text(file, "파일 보내기");
    gtk_box_append(GTK_BOX(input_row), app->input);
    gtk_box_append(GTK_BOX(input_row), emoji);
    gtk_box_append(GTK_BOX(input_row), nudge);
    gtk_box_append(GTK_BOX(input_row), file);
    gtk_box_append(GTK_BOX(input_row), send);
    gtk_box_append(GTK_BOX(area), input_row);

    app->transfer_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->transfer_list),
                                    GTK_SELECTION_NONE);
    GtkWidget *transfer_scroll = mk_scrolled(app->transfer_list, 150);
    gtk_widget_set_vexpand(transfer_scroll, FALSE);
    app->transfer_expander = gtk_expander_new("파일 전송 (0)");
    gtk_expander_set_expanded(GTK_EXPANDER(app->transfer_expander), FALSE);
    gtk_expander_set_child(GTK_EXPANDER(app->transfer_expander), transfer_scroll);
    gtk_widget_add_css_class(app->transfer_expander, "retro-expander");
    gtk_box_append(GTK_BOX(area), app->transfer_expander);

    return area;
}

static GtkWidget *build_chat_page(rt_app_t *app)
{
    GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_position(GTK_PANED(paned), 270);
    gtk_paned_set_resize_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(paned), FALSE);
    gtk_paned_set_start_child(GTK_PANED(paned), build_sidebar(app));
    gtk_paned_set_end_child(GTK_PANED(paned), build_chat_area(app));
    return paned;
}

static gboolean on_window_close(GtkWindow *w, gpointer data)
{
    (void)w;
    rt_app_t *app = data;
    atomic_store(&app->quitting, 1);
    rt_client_disconnect(app);
    rt_settings_save(app);
    return FALSE;
}

static gboolean on_key_pressed(GtkEventControllerKey *controller,
                               guint keyval, guint keycode,
                               GdkModifierType state, gpointer data)
{
    (void)controller;
    (void)keycode;
    rt_app_t *app = data;
    if ((state & GDK_CONTROL_MASK) &&
        (keyval == GDK_KEY_t || keyval == GDK_KEY_T)) {
        rt_theme_cycle(app);
        return TRUE;
    }
    return FALSE;
}

GtkWidget *rt_ui_build(rt_app_t *app)
{
    app->window = gtk_application_window_new(app->application);
    gtk_window_set_title(GTK_WINDOW(app->window), "RetroTalk 95");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1120, 740);
    g_signal_connect(app->window, "close-request", G_CALLBACK(on_window_close), app);
    GtkEventController *keyctl = gtk_event_controller_key_new();
    g_signal_connect(keyctl, "key-pressed", G_CALLBACK(on_key_pressed), app);
    gtk_widget_add_controller(app->window, keyctl);

    app->header = gtk_header_bar_new();
    gtk_widget_add_css_class(app->header, "retro-header");
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(app->header), TRUE);
    app->header_title = mk_label("RetroTalk 95", "retro-header-title");
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(app->header), app->header_title);
    GtkWidget *b_about = mk_button("[?]", "retro-header-button",
                                   G_CALLBACK(on_about), app);
    GtkWidget *b_theme = mk_button("[테마]", "retro-header-button",
                                   G_CALLBACK(on_theme), app);
    GtkWidget *b_motd = mk_button("[MOTD]", "retro-header-button",
                                  G_CALLBACK(on_motd), app);
    GtkWidget *b_logout = mk_button("[로그아웃]", "retro-header-button",
                                    G_CALLBACK(on_logout), app);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), b_logout);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), b_about);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), b_theme);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(app->header), b_motd);
    gtk_window_set_titlebar(GTK_WINDOW(app->window), app->header);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(root, "retro-root");

    app->stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(app->stack),
                                  GTK_STACK_TRANSITION_TYPE_NONE);
    gtk_widget_set_vexpand(app->stack, TRUE);

    app->login_page = build_login_page(app);
    app->chat_page = build_chat_page(app);
    gtk_stack_add_named(GTK_STACK(app->stack), app->login_page, "login");
    gtk_stack_add_named(GTK_STACK(app->stack), app->chat_page, "chat");
    gtk_stack_set_visible_child_name(GTK_STACK(app->stack), "login");
    gtk_box_append(GTK_BOX(root), app->stack);

    GtkWidget *statusbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(statusbar, 3);
    gtk_widget_set_margin_bottom(statusbar, 3);
    gtk_widget_set_margin_start(statusbar, 8);
    gtk_widget_set_margin_end(statusbar, 8);
    gtk_widget_add_css_class(statusbar, "retro-statusbar");
    app->status_label = mk_label("RetroNet에 접속하지 않음", "retro-status-text");
    gtk_widget_set_hexpand(app->status_label, TRUE);
    app->clock_label = mk_label("--:--:--", "retro-clock");
    gtk_box_append(GTK_BOX(statusbar), app->status_label);
    gtk_box_append(GTK_BOX(statusbar), app->clock_label);
    gtk_box_append(GTK_BOX(root), statusbar);

    gtk_window_set_child(GTK_WINDOW(app->window), root);

    rt_theme_load(app);
    gtk_widget_grab_focus(app->login_user);
    g_timeout_add(1000, clock_tick, app);
    return app->window;
}

void rt_app_init(rt_app_t *app)
{
    memset(app, 0, sizeof(*app));
    pthread_mutex_init(&app->send_lock, NULL);
    app->fd = -1;
    atomic_init(&app->connected, 0);
    atomic_init(&app->connecting, 0);
    atomic_init(&app->quitting, 0);
    app->transfers = g_hash_table_new(g_direct_hash, g_direct_equal);
    rt_settings_load(app);
}

void rt_app_shutdown(rt_app_t *app)
{
    atomic_store(&app->quitting, 1);
    rt_client_disconnect(app);
    rt_settings_save(app);
    rt_files_free_all(app);
    g_hash_table_destroy(app->transfers);
    app->transfers = NULL;
    g_list_free_full(app->rooms, g_free);
    g_list_free_full(app->users, g_free);
    g_list_free_full(app->room_users, g_free);
    g_list_free_full(app->files, g_free);
    app->rooms = app->users = app->room_users = app->files = NULL;
    pthread_mutex_destroy(&app->send_lock);
}

gboolean rt_net_event_cb(gpointer data)
{
    rt_net_event_t *ev = data;
    rt_app_t *app = ev->app;
    if (!app || atomic_load(&app->quitting)) {
        g_free(ev->payload);
        g_free(ev);
        return G_SOURCE_REMOVE;
    }

    switch (ev->kind) {
    case RT_NET_CONNECTED:
        rt_ui_set_login_busy(app, 1, ev->message[0] ? ev->message : "인증 중...");
        break;
    case RT_NET_CONNECT_FAILED:
        atomic_store(&app->connecting, 0);
        rt_ui_set_login_busy(app, 0, ev->message[0] ? ev->message : "접속 실패");
        rt_client_disconnect(app);
        break;
    case RT_NET_DISCONNECTED:
        if (atomic_load(&app->connected)) {
            atomic_store(&app->connected, 0);
        }
        if (app->stack &&
            strcmp(gtk_stack_get_visible_child_name(GTK_STACK(app->stack)), "chat") == 0) {
            rt_ui_back_to_login(app, ev->message[0] ? ev->message : "연결이 종료되었습니다.");
        } else {
            rt_ui_set_login_busy(app, 0, ev->message[0] ? ev->message : "연결이 종료되었습니다.");
        }
        break;
    case RT_NET_FRAME:
        rt_ui_handle_frame(app, ev->type, ev->payload, ev->len);
        ev->payload = NULL;
        break;
    case RT_NET_TRANSFER_UPDATE:
        rt_files_update_transfer(app, ev->transfer_id, ev->done, ev->total,
                                 ev->state, ev->message);
        break;
    }

    g_free(ev->payload);
    g_free(ev);
    return G_SOURCE_REMOVE;
}
