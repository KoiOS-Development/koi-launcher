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

/* Small helpers shared by the providers and the window. */
#include <gdk/gdkx.h>
#include <string.h>
#include "koi-launcher.h"

GAppLaunchContext *
launch_context (void)
{
    return G_APP_LAUNCH_CONTEXT (gdk_display_get_app_launch_context (gdk_display_get_default ()));
}

gboolean
spawn (const gchar *const *argv, GError **error)
{
    return g_spawn_async (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, error);
}

gboolean
open_uri (const gchar *uri, GError **error)
{
    GAppLaunchContext *context = launch_context ();
    gboolean ok = g_app_info_launch_default_for_uri (uri, context, error);
    g_object_unref (context);
    return ok;
}

/* Must run before the window hides: on Wayland only a focused window may
 * set the clipboard. The app keeps running, so the text stays available. */
void
copy_text (const gchar *text)
{
    GtkClipboard *clipboard = gtk_clipboard_get_default (gdk_display_get_default ());
    gtk_clipboard_set_text (clipboard, text, -1);
    gtk_clipboard_store (clipboard);
}

static gchar **copied_uris = NULL;

static void
get_files (GtkClipboard *c, GtkSelectionData *data, guint info, gpointer user)
{
    if (info == 0) {
        gchar *joined = g_strjoinv ("\n", copied_uris);
        gchar *text = g_strconcat ("copy\n", joined, NULL);
        gtk_selection_data_set (data, gtk_selection_data_get_target (data), 8, (const guchar *) text,
                                strlen (text));
        g_free (text);
        g_free (joined);
    } else if (info == 1) {
        gtk_selection_data_set_uris (data, copied_uris);
    } else {
        GPtrArray *paths = g_ptr_array_new_with_free_func (g_free);
        for (gchar **uri = copied_uris; *uri != NULL; uri++) {
            GFile *file = g_file_new_for_uri (*uri);
            gchar *path = g_file_get_path (file);
            g_ptr_array_add (paths, path != NULL ? path : g_strdup (*uri));
            g_object_unref (file);
        }
        g_ptr_array_add (paths, NULL);
        gchar *text = g_strjoinv ("\n", (gchar **) paths->pdata);
        gtk_selection_data_set_text (data, text, -1);
        g_free (text);
        g_ptr_array_unref (paths);
    }
}

static void
clear_files (GtkClipboard *c, gpointer user)
{
}

/* Files for pasting into a file manager (x-special/gnome-copied-files),
 * a terminal or an editor (their paths as text). */
void
copy_files (const gchar *const *uris)
{
    g_strfreev (copied_uris);
    copied_uris = g_strdupv ((gchar **) uris);
    static const GtkTargetEntry targets[] = {
        { "x-special/gnome-copied-files", 0, 0 },
        { "text/uri-list", 0, 1 },
        { "UTF8_STRING", 0, 2 },
        { "text/plain;charset=utf-8", 0, 2 },
        { "text/plain", 0, 2 },
    };
    GtkClipboard *clipboard = gtk_clipboard_get_default (gdk_display_get_default ());
    gtk_clipboard_set_with_data (clipboard, targets, G_N_ELEMENTS (targets), get_files, clear_files, NULL);
    gtk_clipboard_store (clipboard);
}

gboolean
can_paste (void)
{
    return GDK_IS_X11_DISPLAY (gdk_display_get_default ()) && have_program ("xdotool");
}

static gboolean
paste_now (gpointer unused)
{
    const gchar *argv[] = { "xdotool", "key", "--clearmodifiers", "ctrl+v", NULL };
    GError *error = NULL;
    if (!spawn (argv, &error)) {
        g_warning ("paste: %s", error->message);
        g_error_free (error);
    }
    return G_SOURCE_REMOVE;
}

/* Press Ctrl+V once the window has hidden and focus is back in the app
 * (call after putting something in the clipboard). */
void
paste_soon (void)
{
    g_timeout_add (150, paste_now, NULL);
}

/* Replace *text with a valid UTF-8 copy (U+FFFD for bad bytes) if it
 * isn't valid: text from files goes through g_utf8_* and GTK. */
void
make_valid_utf8 (gchar **text)
{
    if (g_utf8_validate (*text, -1, NULL))
        return;
    gchar *valid = g_utf8_make_valid (*text, -1);
    g_free (*text);
    *text = valid;
}

/* The end of the first max_chars characters of text, or of text if it is
 * shorter. Never past the terminating nul, even on invalid UTF-8
 * (g_utf8_offset_to_pointer () walks on regardless). */
const gchar *
utf8_cut (const gchar *text, glong max_chars)
{
    const gchar *end = text + strlen (text);
    const gchar *p = text;
    for (glong i = 0; i < max_chars && p < end; i++) {
        p = g_utf8_find_next_char (p, end);
        if (p == NULL)
            return end;
    }
    return p;
}

/* ~/Documents/a.txt */
gchar *
tilde_path (const gchar *path)
{
    const gchar *home = g_get_home_dir ();
    if (strcmp (path, home) == 0)
        return g_strdup ("~");
    size_t len = strlen (home);
    if (strncmp (path, home, len) == 0 && path[len] == '/')
        return g_strconcat ("~", path + len, NULL);
    return g_strdup (path);
}

static GDateTime *
midnight_of (GDateTime *t)
{
    return g_date_time_new_local (g_date_time_get_year (t), g_date_time_get_month (t),
                                  g_date_time_get_day_of_month (t), 0, 0, 0);
}

/* Calendar days from a's date to b's (negative if b is earlier), each in
 * its own time zone. Not the time between divided by 24 hours: around a
 * daylight saving change a day has 23 or 25. */
int
calendar_days_between (GDateTime *a, GDateTime *b)
{
    int year, month, day;
    GDate from, to;
    g_date_clear (&from, 1);
    g_date_clear (&to, 1);
    g_date_time_get_ymd (a, &year, &month, &day);
    g_date_set_dmy (&from, (GDateDay) day, (GDateMonth) month, (GDateYear) year);
    g_date_time_get_ymd (b, &year, &month, &day);
    g_date_set_dmy (&to, (GDateDay) day, (GDateMonth) month, (GDateYear) year);
    return (int) g_date_get_julian (&to) - (int) g_date_get_julian (&from);
}

/* Days between that date and today, by calendar day. */
static int
day_difference (GDateTime *then)
{
    GDateTime *now = g_date_time_new_now_local ();
    int days = calendar_days_between (then, now);
    g_date_time_unref (now);
    return days;
}

/* "Today at 14:05", "Yesterday at 09:12", "Mon 3 Nov at 18:40". */
gchar *
friendly_time (gint64 seconds)
{
    GDateTime *then = g_date_time_new_from_unix_local (seconds);
    int days = day_difference (then);
    gchar *clock = g_date_time_format (then, "%H:%M");
    gchar *result;
    if (days == 0) {
        result = g_strconcat ("Today at ", clock, NULL);
    } else if (days == 1) {
        result = g_strconcat ("Yesterday at ", clock, NULL);
    } else if (days < 7) {
        gchar *day = g_date_time_format (then, "%A at ");
        result = g_strconcat (day, clock, NULL);
        g_free (day);
    } else {
        GDateTime *now = g_date_time_new_now_local ();
        if (g_date_time_get_year (then) == g_date_time_get_year (now)) {
            gchar *date = g_strstrip (g_date_time_format (then, "%e %b at "));
            result = g_strconcat (date, " ", clock, NULL);
            g_free (date);
        } else {
            result = g_strstrip (g_date_time_format (then, "%e %b %Y"));
        }
        g_date_time_unref (now);
    }
    g_free (clock);
    g_date_time_unref (then);
    return result;
}

/* Section header for something dated: Today, Yesterday, This Week, ...
 * Called for every entry of a list, so it compares with today's midnight
 * (worked out once a minute) instead of making dates. */
const gchar *
date_section (gint64 seconds)
{
    static gint64 midnight = 0, midnight_checked = 0;
    gint64 now = g_get_real_time () / 1000000;
    if (now - midnight_checked > 60) {
        GDateTime *n = g_date_time_new_now_local ();
        GDateTime *m = midnight_of (n);
        midnight = g_date_time_to_unix (m);
        g_date_time_unref (m);
        g_date_time_unref (n);
        midnight_checked = now;
    }
    if (seconds >= midnight)
        return "Today";
    /* Days are 86400 s except around DST changes: close enough for a header. */
    gint64 days = (midnight - seconds) / 86400 + 1;
    if (days <= 1)
        return "Yesterday";
    if (days < 7)
        return "This Week";
    if (days < 31)
        return "This Month";
    return "Older";
}

gboolean
have_program (const gchar *name)
{
    gchar *path = g_find_program_in_path (name);
    g_free (path);
    return path != NULL;
}

/* Open the folders holding these files, with the files selected
 * (org.freedesktop.FileManager1), or else the first one's folder. */
gboolean
show_in_folder (const gchar *const *uris, GError **error)
{
    GDBusConnection *bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
    GVariant *reply = NULL;
    if (bus != NULL) {
        reply = g_dbus_connection_call_sync (bus, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                             "org.freedesktop.FileManager1", "ShowItems",
                                             g_variant_new ("(^ass)", uris, ""), NULL, G_DBUS_CALL_FLAGS_NONE,
                                             2000, NULL, NULL);
        g_object_unref (bus);
    }
    if (reply != NULL) {
        g_variant_unref (reply);
        return TRUE;
    }
    gboolean ok = TRUE;
    GFile *file = g_file_new_for_uri (uris[0]);
    GFile *parent = g_file_get_parent (file);
    if (parent != NULL) {
        gchar *uri = g_file_get_uri (parent);
        ok = open_uri (uri, error);
        g_free (uri);
        g_object_unref (parent);
    }
    g_object_unref (file);
    return ok;
}
