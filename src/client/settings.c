/*
 * RetroTalk - settings.c
 * ~/.config/retrotalk/client.ini
 */
#include "client.h"

#include "util.h"

#include <glib/gstdio.h>
#include <string.h>

static char *settings_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "retrotalk", NULL);
    g_mkdir_with_parents(dir, 0700);
    char *path = g_build_filename(dir, "client.ini", NULL);
    g_free(dir);
    return path;
}

void rt_settings_load(rt_app_t *app)
{
    rt_strlcpy(app->server, "127.0.0.1", sizeof(app->server));
    app->port = RT_DEFAULT_PORT;
    app->username[0] = '\0';
    rt_strlcpy(app->theme, "win95", sizeof(app->theme));
    app->sound = 1;

    char *path = settings_path();
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        char *s = g_key_file_get_string(kf, "client", "server", NULL);
        if (s && *s) rt_strlcpy(app->server, s, sizeof(app->server));
        g_free(s);
        int p = g_key_file_get_integer(kf, "client", "port", NULL);
        if (p > 0 && p <= 65535) app->port = p;
        s = g_key_file_get_string(kf, "client", "username", NULL);
        if (s) rt_strlcpy(app->username, s, sizeof(app->username));
        g_free(s);
        s = g_key_file_get_string(kf, "client", "theme", NULL);
        if (s) rt_strlcpy(app->theme, s, sizeof(app->theme));
        g_free(s);
        app->sound = g_key_file_get_boolean(kf, "client", "sound", NULL);
    }
    g_key_file_free(kf);
    g_free(path);

    if (strcmp(app->theme, "win95") != 0 &&
        strcmp(app->theme, "crt") != 0 &&
        strcmp(app->theme, "amber") != 0) {
        rt_strlcpy(app->theme, "win95", sizeof(app->theme));
    }
}

void rt_settings_save(rt_app_t *app)
{
    char *path = settings_path();
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf, "client", "server", app->server);
    g_key_file_set_integer(kf, "client", "port", app->port);
    g_key_file_set_string(kf, "client", "username", app->username);
    g_key_file_set_string(kf, "client", "theme", app->theme);
    g_key_file_set_boolean(kf, "client", "sound", app->sound);
    g_key_file_save_to_file(kf, path, NULL);
    g_key_file_free(kf);
    g_free(path);
}
