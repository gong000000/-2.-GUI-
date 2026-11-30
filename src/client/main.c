/*
 * RetroTalk - client/main.c
 */
#include "client.h"

static void activate(GtkApplication *gtk_app, gpointer data)
{
    rt_app_t *app = data;
    g_print("[debug] activate\n");
    app->application = gtk_app;
    rt_ui_build(app);
    gtk_window_present(GTK_WINDOW(app->window));
}

int main(int argc, char **argv)
{
    g_print("[debug] main start\n");
    g_set_application_name("RetroTalk 95");
    rt_app_t app;
    rt_app_init(&app);

    GtkApplication *gtk_app = gtk_application_new(
        "com.retrotalk.client", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(gtk_app, "activate", G_CALLBACK(activate), &app);

    int status = g_application_run(G_APPLICATION(gtk_app), argc, argv);
    g_print("[debug] run returned %d\n", status);

    rt_app_shutdown(&app);
    g_object_unref(gtk_app);
    return status;
}
