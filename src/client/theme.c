/*
 * RetroTalk - theme.c
 * GTK4 CSS 테마 (Win95 / CRT / Amber).
 */
#include "client.h"

#include "util.h"

#include <string.h>

static const char *fallback_css =
    "window.theme-win95 { background-color: #008080; }"
    "window.theme-crt { background-color: #061006; }"
    "window.theme-amber { background-color: #1a0d00; }"
    ".retro-root { background-color: #c0c0c0; }"
    ".retro-title { font-size: 30px; font-weight: bold; color: #000080; }"
    ".retro-header { background-color: #000080; color: #ffffff; }"
    "button { border-radius: 0; padding: 4px 10px; }"
    "entry, textview { border-radius: 0; }";

static char *load_css_text(void)
{
    char *cwd = g_get_current_dir();
    char *path = g_build_filename(cwd, "assets", "retrotalk.css", NULL);
    char *text = NULL;
    if (!g_file_get_contents(path, &text, NULL, NULL)) {
        g_free(text);
        text = g_strdup(fallback_css);
    }
    g_free(path);
    g_free(cwd);
    return text;
}

void rt_theme_load(rt_app_t *app)
{
    char *css = load_css_text();
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1);
    GdkDisplay *display = gdk_display_get_default();
    if (display) {
        gtk_style_context_add_provider_for_display(
            display, GTK_STYLE_PROVIDER(provider),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    g_object_unref(provider);
    g_free(css);

    rt_theme_apply(app, app->theme);
}

void rt_theme_apply(rt_app_t *app, const char *name)
{
    if (!app || !app->window) return;
    const char *themes[] = {"theme-win95", "theme-crt", "theme-amber"};
    for (int i = 0; i < 3; ++i) {
        gtk_widget_remove_css_class(app->window, themes[i]);
    }
    if (!name || strcmp(name, "crt") == 0) {
        gtk_widget_add_css_class(app->window, "theme-crt");
        rt_strlcpy(app->theme, "crt", sizeof(app->theme));
    } else if (strcmp(name, "amber") == 0) {
        gtk_widget_add_css_class(app->window, "theme-amber");
        rt_strlcpy(app->theme, "amber", sizeof(app->theme));
    } else {
        gtk_widget_add_css_class(app->window, "theme-win95");
        rt_strlcpy(app->theme, "win95", sizeof(app->theme));
    }
    rt_settings_save(app);
    rt_ui_set_status(app, "테마: %s", app->theme);
}

void rt_theme_cycle(rt_app_t *app)
{
    if (!app) return;
    if (strcmp(app->theme, "win95") == 0) {
        rt_theme_apply(app, "crt");
    } else if (strcmp(app->theme, "crt") == 0) {
        rt_theme_apply(app, "amber");
    } else {
        rt_theme_apply(app, "win95");
    }
}
