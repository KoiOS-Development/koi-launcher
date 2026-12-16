/*
 * Copyright (C) 2026 Ukay Khing Marma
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

/* Three CSS layers above the GTK theme: data/launcher.css (built in), the
 * corner radii taken from the theme (radii_css), then
 * ~/.config/koi-launcher/gtk.css, reloaded whenever it's saved. */
#include <glib/gstdio.h>
#include "koi-launcher.h"

static GtkCssProvider *user;
static GtkCssProvider *radii;
static GFileMonitor *monitor;
static GFile *user_file;

/* GTK 3 only reports the radius as "border-radius" (an int). Takes the probe. */
static int
theme_radius (GtkWidget *probe)
{
    g_object_ref_sink (probe);
    GtkStyleContext *ctx = gtk_widget_get_style_context (probe);
    int r = 0;
    gtk_style_context_get (ctx, gtk_style_context_get_state (ctx), "border-radius", &r, NULL);
    gtk_widget_destroy (probe);
    g_object_unref (probe);
    return MAX (r, 0);
}

static gchar *
radii_css (int surface, int control)
{
    return g_strdup_printf ("\n"
        "window.composited .launcher,\n"
        "window.frosted .launcher,\n"
        ".launcher .actions-panel {\n"
        "  border-radius: %dpx;\n"
        "}\n"
        ".launcher entry.query {\n"
        "  border-radius: %dpx %dpx 0 0;\n"
        "}\n"
        ".launcher .footer {\n"
        "  border-radius: 0 0 %dpx %dpx;\n"
        "}\n"
        ".launcher list row.result,\n"
        ".launcher list.actions row,\n"
        ".launcher label.key,\n"
        ".launcher .scope-pill,\n"
        ".launcher row label.alias,\n"
        ".launcher .form entry,\n"
        ".launcher combobox.filter button,\n"
        ".launcher .footer button.footer-button {\n"
        "  border-radius: %dpx;\n"
        "}\n", surface, surface, surface, surface, surface, control);
}

/* The launcher has no radius of its own: the frame and the actions panel
 * float like a popover, so they take the theme's popover radius; rows,
 * key caps, pills and fields take its button radius. A theme without them
 * gets square corners. */
static void
load_radii (void)
{
    gchar *css = radii_css (theme_radius (gtk_popover_new (NULL)), theme_radius (gtk_button_new ()));
    GError *error = NULL;
    if (!gtk_css_provider_load_from_data (radii, css, -1, &error)) {
        g_warning ("radii: %s", error->message);
        g_error_free (error);
    }
    g_free (css);
}

static gboolean
load_radii_later (gpointer unused)
{
    load_radii ();
    return G_SOURCE_REMOVE;
}

/* A new theme's styles apply after the notify: read them after. */
static void
theme_changed (GtkSettings *settings, GParamSpec *pspec, gpointer unused)
{
    g_idle_add (load_radii_later, NULL);
}

static void
load_user (void)
{
    GError *error = NULL;
    gboolean ok = g_file_query_exists (user_file, NULL)
                ? gtk_css_provider_load_from_file (user, user_file, &error)
                : gtk_css_provider_load_from_data (user, "", -1, &error);
    if (!ok) {
        gchar *path = g_file_get_path (user_file);
        g_warning ("%s: %s", path, error->message);
        g_free (path);
        g_error_free (error);
    }
}

static void
user_changed (GFileMonitor *m, GFile *file, GFile *other, GFileMonitorEvent event, gpointer unused)
{
    load_user ();
}

static void
parsing_error (GtkCssProvider *provider, GtkCssSection *section, GError *error, gpointer unused)
{
    gchar *path = g_file_get_path (user_file);
    g_warning ("%s:%u: %s", path, gtk_css_section_get_start_line (section) + 1, error->message);
    g_free (path);
}

void
style_init (void)
{
    GdkScreen *screen = gdk_screen_get_default ();
    GtkCssProvider *builtin = gtk_css_provider_new ();
    gtk_css_provider_load_from_resource (builtin, "/org/koi/launcher/launcher.css");
    gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (builtin),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref (builtin);
    radii = gtk_css_provider_new ();
    user = gtk_css_provider_new ();
    gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (radii),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    gtk_style_context_add_provider_for_screen (screen, GTK_STYLE_PROVIDER (user),
                                               GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
    load_radii ();
    g_signal_connect (gtk_settings_get_default (), "notify::gtk-theme-name", G_CALLBACK (theme_changed), NULL);

    user_file = g_file_new_build_filename (g_get_user_config_dir (), "koi-launcher", "gtk.css", NULL);
    g_signal_connect (user, "parsing-error", G_CALLBACK (parsing_error), NULL);
    /* A file can only be watched if its folder exists. */
    gchar *dir = g_path_get_dirname (g_file_peek_path (user_file));
    g_mkdir_with_parents (dir, 0755);
    g_free (dir);
    GError *error = NULL;
    monitor = g_file_monitor_file (user_file, G_FILE_MONITOR_NONE, NULL, &error);
    if (monitor != NULL) {
        g_signal_connect (monitor, "changed", G_CALLBACK (user_changed), NULL);
    } else {
        g_warning ("can't watch %s: %s", g_file_peek_path (user_file), error->message);
        g_error_free (error);
    }
    load_user ();
}
