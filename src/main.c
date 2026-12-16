/*
 * Copyright (C) 2026 Ukay Khing Marma
 * Copyright (C) 2026 Fahim Abrar Saikat
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

/* koi-launcher: a keyboard-first launcher in the spirit of Raycast.
 * One instance per session: running it again shows or hides the window,
 * so bind the plain command to a key. See README.md. */
#include "config.h"
#include "koi-launcher.h"

static gboolean start_hidden = FALSE;
static gchar *pending_run = NULL;
static GtkWidget *window = NULL;

/* --run <id>: in the running instance if there is one. */
static void
run_item (GSimpleAction *action, GVariant *parameter, gpointer app)
{
    if (window == NULL) {
        start_hidden = TRUE;
        g_application_activate (app);
    }
    launcher_window_run_id (window, g_variant_get_string (parameter, NULL));
}

static gint
handle_local_options (GApplication *app, GVariantDict *options, gpointer unused)
{
    /* Before registering: works whether or not an instance is running. */
    if (g_variant_dict_contains (options, "version")) {
        g_print ("koi-launcher %s\n\n"
                 "Copyright (c) 2026\n"
                 "\tThe Koi OS developers.\n\n"
                 "Please report bugs to <https://github.com/KoiOS-Development/koi-launcher/issues>.\n",
                 PACKAGE_VERSION);
        return 0;
    }
    GVariant *run = g_variant_dict_lookup_value (options, "run", G_VARIANT_TYPE_STRING);
    if (!g_variant_dict_contains (options, "background") && run == NULL)
        return -1;
    GError *error = NULL;
    if (!g_application_register (app, NULL, &error)) {
        g_printerr ("koi-launcher: %s\n", error->message);
        g_error_free (error);
        g_clear_pointer (&run, g_variant_unref);
        return 1;
    }
    if (g_application_get_is_remote (app)) {
        if (run != NULL)
            g_action_group_activate_action (G_ACTION_GROUP (app), "run-item", run);
        /* With --background alone: already running, nothing to do. */
        g_clear_pointer (&run, g_variant_unref);
        return 0;
    }
    start_hidden = TRUE;
    if (run != NULL) {
        pending_run = g_variant_dup_string (run, NULL);
        g_variant_unref (run);
    }
    return -1;
}

static void
activate (GApplication *app, gpointer unused)
{
    if (window == NULL) {
        /* Stay alive while the window is hidden. */
        g_application_hold (app);
        style_init ();
        window = launcher_window_new (GTK_APPLICATION (app));
        if (pending_run != NULL) {
            gchar *id = pending_run;
            pending_run = NULL;
            launcher_window_run_id (window, id);
            g_free (id);
        }
        if (start_hidden)
            return;
    }
    launcher_window_toggle (window);
}

int
main (int argc, char **argv)
{
    GtkApplication *app = gtk_application_new ("org.koi.Launcher", G_APPLICATION_DEFAULT_FLAGS);
    g_application_add_main_option (G_APPLICATION (app), "background", 'b', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE,
                                   "Start hidden (for autostart), so the first toggle is instant", NULL);
    g_application_add_main_option (G_APPLICATION (app), "version", 'V', G_OPTION_FLAG_NONE, G_OPTION_ARG_NONE,
                                   "Print version information and exit", NULL);
    g_application_add_main_option (G_APPLICATION (app), "run", 'r', G_OPTION_FLAG_NONE, G_OPTION_ARG_STRING,
                                   "Run an item's main action by id (what hotkeys call)", "ID");
    GSimpleAction *run = g_simple_action_new ("run-item", G_VARIANT_TYPE_STRING);
    g_signal_connect (run, "activate", G_CALLBACK (run_item), app);
    g_action_map_add_action (G_ACTION_MAP (app), G_ACTION (run));
    g_object_unref (run);
    g_signal_connect (app, "handle-local-options", G_CALLBACK (handle_local_options), NULL);
    g_signal_connect (app, "activate", G_CALLBACK (activate), NULL);
    int status = g_application_run (G_APPLICATION (app), argc, argv);
    g_object_unref (app);
    return status;
}
