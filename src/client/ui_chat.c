/*
 * RetroTalk - ui_chat.c
 * 채팅방/사용자 목록, 채팅 렌더링, 서버 프레임 처리.
 */
#include "client.h"

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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

static void update_profile_from_users(rt_app_t *app)
{
    for (GList *it = app->users; it; it = it->next) {
        rt_user_t *u = it->data;
        if (u->id == app->user_id) {
            rt_strlcpy(app->nickname, u->nickname, sizeof(app->nickname));
            rt_strlcpy(app->avatar, u->avatar, sizeof(app->avatar));
            rt_strlcpy(app->status, u->status, sizeof(app->status));
            if (app->profile_avatar)
                gtk_label_set_text(GTK_LABEL(app->profile_avatar), app->avatar);
            if (app->profile_nick)
                gtk_label_set_text(GTK_LABEL(app->profile_nick), app->nickname);
            if (app->profile_status)
                gtk_label_set_text(GTK_LABEL(app->profile_status), app->status);
            break;
        }
    }
}

void rt_ui_rebuild_rooms(rt_app_t *app)
{
    if (!app->room_list) return;
    clear_listbox(app->room_list);
    for (GList *it = app->rooms; it; it = it->next) {
        rt_room_t *r = it->data;
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_margin_top(box, 3);
        gtk_widget_set_margin_bottom(box, 3);
        gtk_widget_set_margin_start(box, 4);
        gtk_widget_set_margin_end(box, 4);

        char *name = g_markup_printf_escaped(
            r->unread > 0 ? "<b>#%s</b>" : "#%s", r->name);
        GtkWidget *label = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(label), name);
        gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
        g_free(name);
        gtk_box_append(GTK_BOX(box), label);

        if (r->is_private) {
            GtkWidget *lock = gtk_label_new("[잠금]");
            gtk_widget_add_css_class(lock, "retro-lock");
            gtk_box_append(GTK_BOX(box), lock);
        }
        if (r->unread > 0) {
            char ubuf[32];
            snprintf(ubuf, sizeof(ubuf), "(%d)", r->unread);
            GtkWidget *badge = gtk_label_new(ubuf);
            gtk_widget_add_css_class(badge, "retro-unread");
            gtk_box_append(GTK_BOX(box), badge);
        }

        char *tip = g_strdup_printf("%s\n%s\n%d명 · 만든 사람: %s",
                                    r->name, r->topic, r->member_count,
                                    r->owner_name);
        gtk_widget_set_tooltip_text(row, tip);
        g_free(tip);
        g_object_set_data(G_OBJECT(row), "room_id", GINT_TO_POINTER(r->id));
        if (r->id == app->current_room) {
            gtk_widget_add_css_class(box, "selected-room");
        }
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        gtk_list_box_append(GTK_LIST_BOX(app->room_list), row);
        if (r->id == app->current_room) {
            gtk_list_box_select_row(GTK_LIST_BOX(app->room_list),
                                    GTK_LIST_BOX_ROW(row));
        }
    }
}

void rt_ui_rebuild_users(rt_app_t *app)
{
    if (!app->user_list) return;
    clear_listbox(app->user_list);
    for (GList *it = app->users; it; it = it->next) {
        rt_user_t *u = it->data;
        GtkWidget *row = gtk_list_box_row_new();
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_margin_top(box, 3);
        gtk_widget_set_margin_bottom(box, 3);
        gtk_widget_set_margin_start(box, 4);
        gtk_widget_set_margin_end(box, 4);

        GtkWidget *av = gtk_label_new(u->avatar[0] ? u->avatar : "☺");
        gtk_widget_add_css_class(av, "retro-avatar-small");
        gtk_box_append(GTK_BOX(box), av);

        GtkWidget *vb = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_set_hexpand(vb, TRUE);
        char *n = g_markup_printf_escaped(
            u->online ? "<b>%s</b>" : "%s", u->nickname);
        GtkWidget *nick = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(nick), n);
        gtk_label_set_xalign(GTK_LABEL(nick), 0.0f);
        g_free(n);
        GtkWidget *st = gtk_label_new(u->status);
        gtk_label_set_xalign(GTK_LABEL(st), 0.0f);
        gtk_label_set_ellipsize(GTK_LABEL(st), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(st, "retro-user-status");
        gtk_box_append(GTK_BOX(vb), nick);
        gtk_box_append(GTK_BOX(vb), st);
        gtk_box_append(GTK_BOX(box), vb);

        GtkWidget *dot = gtk_label_new(u->online ? "●" : "○");
        gtk_widget_add_css_class(dot, u->online ? "retro-online" : "retro-offline");
        gtk_box_append(GTK_BOX(box), dot);

        char *tip = g_strdup_printf("@%s\n%s", u->username, u->status);
        gtk_widget_set_tooltip_text(row, tip);
        g_free(tip);
        g_object_set_data_full(G_OBJECT(row), "username",
                               g_strdup(u->username), g_free);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        gtk_list_box_append(GTK_LIST_BOX(app->user_list), row);
    }
    update_profile_from_users(app);
}

void rt_ui_chat_clear(rt_app_t *app)
{
    if (!app->chat_buffer) return;
    gtk_text_buffer_set_text(app->chat_buffer, "", 0);
    app->last_message_id = 0;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(app->chat_buffer, &end);
    GtkTextMark *mark = gtk_text_buffer_get_mark(app->chat_buffer, "rt-end");
    if (mark) {
        gtk_text_buffer_move_mark(app->chat_buffer, mark, &end);
    } else {
        gtk_text_buffer_create_mark(app->chat_buffer, "rt-end", &end, FALSE);
    }
}

void rt_ui_chat_append(rt_app_t *app, const char *sender, const char *text,
                       int kind, time_t when, int file_id, int is_dm,
                       const char *target)
{
    (void)file_id;
    if (!app->chat_buffer) return;
    if (!sender) sender = "system";
    if (!text) text = "";
    if (when == 0) when = time(NULL);

    char ts[32];
    rt_format_time(when, ts, sizeof(ts));
    char *expanded = rt_emoticon_expand(text);

    GtkTextIter end;
    gtk_text_buffer_get_end_iter(app->chat_buffer, &end);
    gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, ts, -1,
                                     app->tag_time, NULL);
    gtk_text_buffer_insert(app->chat_buffer, &end, "  ", -1);

    if (kind == RT_KIND_SYSTEM) {
        char *line = g_strdup_printf("*** %s ***", expanded);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, line, -1,
                                         app->tag_system, NULL);
        g_free(line);
    } else if (kind == RT_KIND_EMOTE) {
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, "* ", -1,
                                         app->tag_emote, NULL);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, sender, -1,
                                         app->tag_nick, NULL);
        gtk_text_buffer_insert(app->chat_buffer, &end, " ", -1);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, expanded, -1,
                                         app->tag_emote, NULL);
    } else if (is_dm) {
        char *prefix = g_strdup_printf("[귓속말] %s → %s: ",
                                       sender, target ? target : "?");
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, prefix, -1,
                                         app->tag_dm, NULL);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, expanded, -1,
                                         app->tag_dm, NULL);
        g_free(prefix);
    } else if (kind == RT_KIND_FILE) {
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, sender, -1,
                                         app->tag_nick, NULL);
        gtk_text_buffer_insert(app->chat_buffer, &end, ": ", -1);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, "[파일] ", -1,
                                         app->tag_file, NULL);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, expanded, -1,
                                         app->tag_file, NULL);
        gtk_text_buffer_insert(app->chat_buffer, &end,
                               "  (파일함에서 내려받기)", -1);
    } else {
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, sender, -1,
                                         app->tag_nick, NULL);
        gtk_text_buffer_insert(app->chat_buffer, &end, ": ", -1);
        gtk_text_buffer_insert_with_tags(app->chat_buffer, &end, expanded, -1,
                                         app->tag_text, NULL);
    }
    gtk_text_buffer_insert(app->chat_buffer, &end, "\n", -1);

    GtkTextMark *mark = gtk_text_buffer_get_mark(app->chat_buffer, "rt-end");
    if (mark) {
        gtk_text_buffer_move_mark(app->chat_buffer, mark, &end);
        gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(app->chat_view), mark);
    }
    g_free(expanded);
}

void rt_ui_enter_room(rt_app_t *app, const rt_room_t *room)
{
    if (!app || !room) return;
    app->current_room = room->id;
    app->current_room_members = room->member_count;
    rt_strlcpy(app->current_room_name, room->name, sizeof(app->current_room_name));
    rt_strlcpy(app->current_room_topic, room->topic, sizeof(app->current_room_topic));

    char *title = g_strdup_printf("# %s", room->name);
    gtk_label_set_text(GTK_LABEL(app->room_title), title);
    g_free(title);
    gtk_label_set_text(GTK_LABEL(app->room_topic),
                       room->topic[0] ? room->topic : "(주제 없음)");
    char count[32];
    snprintf(count, sizeof(count), "%d명", room->member_count);
    gtk_label_set_text(GTK_LABEL(app->room_count), count);
    gtk_label_set_text(GTK_LABEL(app->read_label), "");
    gtk_label_set_text(GTK_LABEL(app->typing_label), "");

    char header[128];
    snprintf(header, sizeof(header), "RetroTalk 95 — #%s", room->name);
    gtk_label_set_text(GTK_LABEL(app->header_title), header);
    gtk_window_set_title(GTK_WINDOW(app->window), header);

    for (GList *it = app->rooms; it; it = it->next) {
        rt_room_t *r = it->data;
        if (r->id == room->id) {
            r->unread = 0;
            break;
        }
    }
    rt_ui_rebuild_rooms(app);
    rt_files_clear_room(app);
    rt_ui_chat_clear(app);
    rt_ui_set_status(app, "#%s · %d명 · %s", room->name,
                     room->member_count, room->topic);
    gtk_widget_grab_focus(app->input);
}

static void parse_room_list(rt_app_t *app, const rt_fields_t *f)
{
    int n = rt_fields_get_int(f, 0, 0);
    GList *rooms = NULL;
    int idx = 1;
    for (int i = 0; i < n && idx + 7 < f->count; ++i) {
        rt_room_t *r = g_new0(rt_room_t, 1);
        r->id = rt_fields_get_int(f, idx++, 0);
        rt_strlcpy(r->name, rt_fields_get(f, idx++), sizeof(r->name));
        rt_strlcpy(r->topic, rt_fields_get(f, idx++), sizeof(r->topic));
        rt_strlcpy(r->owner_name, rt_fields_get(f, idx++), sizeof(r->owner_name));
        r->is_private = rt_fields_get_int(f, idx++, 0);
        r->is_member = rt_fields_get_int(f, idx++, 0);
        r->member_count = rt_fields_get_int(f, idx++, 0);
        r->unread = rt_fields_get_int(f, idx++, 0);
        rooms = g_list_append(rooms, r);
    }
    g_list_free_full(app->rooms, g_free);
    app->rooms = rooms;
    rt_ui_rebuild_rooms(app);
}

static void parse_user_list(rt_app_t *app, const rt_fields_t *f, int room_scope)
{
    /* ROOM_USERS는 [room_id][count][users...], USER_LIST는 [count][users...] */
    int n = rt_fields_get_int(f, room_scope ? 1 : 0, 0);
    int idx = room_scope ? 2 : 1;
    GList *users = NULL;
    for (int i = 0; i < n && idx + 5 < f->count; ++i) {
        rt_user_t *u = g_new0(rt_user_t, 1);
        u->id = rt_fields_get_int(f, idx++, 0);
        rt_strlcpy(u->username, rt_fields_get(f, idx++), sizeof(u->username));
        rt_strlcpy(u->nickname, rt_fields_get(f, idx++), sizeof(u->nickname));
        rt_strlcpy(u->status, rt_fields_get(f, idx++), sizeof(u->status));
        rt_strlcpy(u->avatar, rt_fields_get(f, idx++), sizeof(u->avatar));
        u->online = rt_fields_get_int(f, idx++, 0);
        users = g_list_append(users, u);
    }
    if (room_scope) {
        g_list_free_full(app->room_users, g_free);
        app->room_users = users;
        int room_id = rt_fields_get_int(f, 0, 0);
        if (room_id == app->current_room) {
            app->current_room_members = n;
            char count[32];
            snprintf(count, sizeof(count), "%d명", n);
            gtk_label_set_text(GTK_LABEL(app->room_count), count);
        }
        rt_ui_rebuild_members(app);
    } else {
        g_list_free_full(app->users, g_free);
        app->users = users;
        rt_ui_rebuild_users(app);
    }
}

static void handle_history(rt_app_t *app, const rt_fields_t *f)
{
    int room_id = rt_fields_get_int(f, 0, 0);
    int n = rt_fields_get_int(f, 1, 0);
    if (room_id != app->current_room) return;
    rt_ui_chat_clear(app);
    int idx = 2;
    long long max_id = 0;
    for (int i = 0; i < n && idx + 6 < f->count; ++i) {
        long long id = rt_fields_get_ll(f, idx++, 0);
        idx++; /* sender_id */
        const char *sender = rt_fields_get(f, idx++);
        int kind = rt_fields_get_int(f, idx++, 0);
        time_t when = (time_t)rt_fields_get_ll(f, idx++, 0);
        const char *text = rt_fields_get(f, idx++);
        int file_id = rt_fields_get_int(f, idx++, 0);
        rt_ui_chat_append(app, sender, text, kind, when, file_id, 0, NULL);
        if (id > max_id) max_id = id;
    }
    app->last_message_id = max_id;
    if (max_id > 0) {
        char rid[16], mid[32];
        snprintf(rid, sizeof(rid), "%d", room_id);
        snprintf(mid, sizeof(mid), "%lld", max_id);
        const char *fields[2] = {rid, mid};
        rt_client_send_fields(app, RT_C2S_READ, fields, 2);
    }
    rt_ui_set_status(app, "#%s · 히스토리 %d개", app->current_room_name, n);
}

static gboolean show_motd_idle(gpointer data)
{
    rt_ui_show_motd(data);
    return G_SOURCE_REMOVE;
}

void rt_ui_handle_frame(rt_app_t *app, uint8_t type,
                        uint8_t *payload, uint32_t len)
{
    if (!app || !payload) {
        g_free(payload);
        return;
    }

    if (type == RT_S2C_FILE_LIST || type == RT_S2C_FILE_READY ||
        type == RT_S2C_FILE_CHUNK || type == RT_S2C_FILE_DONE ||
        type == RT_S2C_FILE_UPLOAD_READY || type == RT_S2C_FILE_PROGRESS) {
        rt_files_handle_frame(app, type, payload, len);
        return;
    }

    rt_fields_t f;
    if (rt_fields_parse(payload, len, &f) != 0) {
        g_free(payload);
        return;
    }

    switch (type) {
    case RT_S2C_WELCOME: {
        app->user_id = rt_fields_get_int(&f, 0, 0);
        rt_strlcpy(app->username, rt_fields_get(&f, 1), sizeof(app->username));
        rt_strlcpy(app->nickname, rt_fields_get(&f, 2), sizeof(app->nickname));
        app->role = rt_fields_get_int(&f, 3, 0);
        rt_strlcpy(app->motd, rt_fields_get(&f, 4), sizeof(app->motd));
        rt_ui_set_login_busy(app, 0, "접속 완료");
        gtk_stack_set_visible_child_name(GTK_STACK(app->stack), "chat");
        gtk_label_set_text(GTK_LABEL(app->profile_nick), app->nickname);
        gtk_label_set_text(GTK_LABEL(app->profile_status), "온라인");
        gtk_label_set_text(GTK_LABEL(app->profile_avatar), "☺");
        gtk_label_set_text(GTK_LABEL(app->header_title), "RetroTalk 95");
        rt_ui_set_status(app, "RetroNet 접속 완료 · %s:%d", app->server, app->port);
        app->last_ping = g_get_monotonic_time();
        gtk_widget_grab_focus(app->input);
        g_idle_add(show_motd_idle, app);
        break;
    }
    case RT_S2C_ROOM_LIST:
        parse_room_list(app, &f);
        break;
    case RT_S2C_USER_LIST:
        parse_user_list(app, &f, 0);
        break;
    case RT_S2C_ROOM_USERS:
        parse_user_list(app, &f, 1);
        break;
    case RT_S2C_ROOM_JOINED: {
        rt_room_t room;
        memset(&room, 0, sizeof(room));
        room.id = rt_fields_get_int(&f, 0, 0);
        rt_strlcpy(room.name, rt_fields_get(&f, 1), sizeof(room.name));
        rt_strlcpy(room.topic, rt_fields_get(&f, 2), sizeof(room.topic));
        rt_strlcpy(room.owner_name, rt_fields_get(&f, 3), sizeof(room.owner_name));
        room.is_private = rt_fields_get_int(&f, 4, 0);
        room.member_count = rt_fields_get_int(&f, 5, 0);
        room.is_system = rt_fields_get_int(&f, 6, 0);
        room.is_member = 1;
        rt_ui_enter_room(app, &room);
        break;
    }
    case RT_S2C_HISTORY:
        handle_history(app, &f);
        break;
    case RT_S2C_CHAT: {
        long long id = rt_fields_get_ll(&f, 0, 0);
        int room_id = rt_fields_get_int(&f, 1, 0);
        int sender_id = rt_fields_get_int(&f, 2, 0);
        const char *sender = rt_fields_get(&f, 3);
        int kind = rt_fields_get_int(&f, 4, 0);
        time_t when = (time_t)rt_fields_get_ll(&f, 5, 0);
        const char *text = rt_fields_get(&f, 6);
        int file_id = rt_fields_get_int(&f, 7, 0);

        if (room_id == app->current_room) {
            rt_ui_chat_append(app, sender, text, kind, when, file_id, 0, NULL);
            if (id > app->last_message_id) {
                app->last_message_id = id;
                char rid[16], mid[32];
                snprintf(rid, sizeof(rid), "%d", room_id);
                snprintf(mid, sizeof(mid), "%lld", id);
                const char *fields[2] = {rid, mid};
                rt_client_send_fields(app, RT_C2S_READ, fields, 2);
            }
            if (sender_id != app->user_id &&
                !gtk_window_is_active(GTK_WINDOW(app->window))) {
                if (app->sound) {
                    GdkDisplay *d = gdk_display_get_default();
                    if (d) gdk_display_beep(d);
                }
            }
        } else {
            for (GList *it = app->rooms; it; it = it->next) {
                rt_room_t *r = it->data;
                if (r->id == room_id) {
                    r->unread++;
                    break;
                }
            }
            rt_ui_rebuild_rooms(app);
            rt_ui_set_status(app, "#%d에 새 메시지: %s", room_id, text);
        }
        break;
    }
    case RT_S2C_TYPING: {
        int room_id = rt_fields_get_int(&f, 0, 0);
        const char *who = rt_fields_get(&f, 1);
        if (room_id == app->current_room && strcmp(who, app->nickname) != 0) {
            char buf[128];
            snprintf(buf, sizeof(buf), "%s님이 입력 중...", who);
            gtk_label_set_text(GTK_LABEL(app->typing_label), buf);
            app->typing_until = g_get_monotonic_time() + 3 * G_TIME_SPAN_SECOND;
        }
        break;
    }
    case RT_S2C_NUDGE: {
        int room_id = rt_fields_get_int(&f, 1, 0);
        if (room_id == app->current_room) {
            rt_ui_flash_nudge(app);
            rt_ui_set_status(app, "*** %s님이 넛지를 보냈습니다! ***",
                             rt_fields_get(&f, 0));
        }
        break;
    }
    case RT_S2C_DM: {
        const char *sender = rt_fields_get(&f, 1);
        const char *target = rt_fields_get(&f, 2);
        time_t when = (time_t)rt_fields_get_ll(&f, 3, 0);
        const char *text = rt_fields_get(&f, 4);
        rt_ui_chat_append(app, sender, text, RT_KIND_CHAT, when, 0, 1, target);
        if (app->sound) {
            GdkDisplay *d = gdk_display_get_default();
            if (d) gdk_display_beep(d);
        }
        rt_ui_set_status(app, "귓속말: %s", sender);
        break;
    }
    case RT_S2C_READ_STATE: {
        int room_id = rt_fields_get_int(&f, 0, 0);
        if (room_id == app->current_room) {
            char buf[256];
            snprintf(buf, sizeof(buf), "읽음: %s (message #%s)",
                     rt_fields_get(&f, 1), rt_fields_get(&f, 2));
            gtk_label_set_text(GTK_LABEL(app->read_label), buf);
        }
        break;
    }
    case RT_S2C_MOTD:
        rt_strlcpy(app->motd, rt_fields_get(&f, 0), sizeof(app->motd));
        rt_ui_set_status(app, "MOTD가 갱신되었습니다.");
        rt_ui_show_motd(app);
        break;
    case RT_S2C_OK: {
        int req = rt_fields_get_int(&f, 0, 0);
        const char *msg = rt_fields_get(&f, 1);
        rt_ui_set_status(app, "%s", msg);
        if (req == RT_C2S_ADMIN || req == RT_C2S_PROFILE) {
            rt_ui_show_message(app, "RetroTalk", "%s", msg);
        }
        break;
    }
    case RT_S2C_ERROR: {
        int code = rt_fields_get_int(&f, 0, 0);
        const char *msg = rt_fields_get(&f, 1);
        if (app->stack &&
            strcmp(gtk_stack_get_visible_child_name(GTK_STACK(app->stack)), "chat") != 0) {
            rt_ui_set_login_busy(app, 0, msg);
            if (code == RT_ERR_AUTH) rt_client_disconnect(app);
        } else if (code == RT_ERR_RATE) {
            rt_ui_set_status(app, "%s", msg);
        } else {
            rt_ui_show_error(app, "%s", msg);
        }
        break;
    }
    case RT_S2C_KICKED:
        rt_ui_show_message(app, "접속 종료", "%s", rt_fields_get(&f, 0));
        rt_ui_back_to_login(app, rt_fields_get(&f, 0));
        break;
    case RT_S2C_SERVER_SHUTDOWN:
        rt_ui_show_message(app, "서버 종료", "%s", rt_fields_get(&f, 0));
        rt_ui_back_to_login(app, "서버가 종료되었습니다.");
        break;
    case RT_S2C_PONG:
        break;
    default:
        break;
    }
    rt_fields_free(&f);
}
