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

/* What was used, how often and when: ranks results ("frecency") and fills
 * the "Recent" section. Stored in $XDG_DATA_HOME/koi-launcher/history.ini,
 * one group per item id. */
#include <math.h>
#include <glib/gstdio.h>
#include "koi-launcher.h"

/* The most kept: past it, the least recently used go. */
#define MAX_ENTRIES 300

struct _History {
    GKeyFile *file;
    gchar *path;
};

History *
history_new (void)
{
    History *h = g_new0 (History, 1);
    h->file = g_key_file_new ();
    h->path = g_build_filename (g_get_user_data_dir (), "koi-launcher", "history.ini", NULL);
    /* First run: nothing there. */
    g_key_file_load_from_file (h->file, h->path, G_KEY_FILE_NONE, NULL);
    return h;
}

void
history_free (History *h)
{
    g_key_file_free (h->file);
    g_free (h->path);
    g_free (h);
}

static int
count (History *h, const gchar *id)
{
    return g_key_file_get_integer (h->file, id, "count", NULL);
}

static gint64
last_used (History *h, const gchar *id)
{
    return g_key_file_get_int64 (h->file, id, "last", NULL);
}

static void
save (History *h)
{
    gchar *dir = g_path_get_dirname (h->path);
    g_mkdir_with_parents (dir, 0755);
    g_free (dir);
    GError *error = NULL;
    if (!g_key_file_save_to_file (h->file, h->path, &error)) {
        g_warning ("can't save %s: %s", h->path, error->message);
        g_error_free (error);
    }
}

void
history_used (History *h, const gchar *id)
{
    g_key_file_set_integer (h->file, id, "count", count (h, id) + 1);
    g_key_file_set_int64 (h->file, id, "last", g_get_real_time () / 1000000);
    save (h);
}

static gint
by_last_used (gconstpointer a, gconstpointer b, gpointer h)
{
    gint64 d = last_used (h, *(const gchar *const *) b) - last_used (h, *(const gchar *const *) a);
    return d > 0 ? 1 : (d < 0 ? -1 : 0);
}

void
history_prune (History *h, HistoryExists exists, gpointer data)
{
    gchar **groups = g_key_file_get_groups (h->file, NULL);
    GPtrArray *kept = g_ptr_array_new ();
    gboolean changed = FALSE;
    for (gchar **id = groups; *id != NULL; id++) {
        if (exists (*id, data)) {
            g_ptr_array_add (kept, *id);
        } else {
            g_key_file_remove_group (h->file, *id, NULL);
            changed = TRUE;
        }
    }
    if (kept->len > MAX_ENTRIES) {
        g_ptr_array_sort_with_data (kept, by_last_used, h);
        for (guint i = MAX_ENTRIES; i < kept->len; i++)
            g_key_file_remove_group (h->file, g_ptr_array_index (kept, i), NULL);
        changed = TRUE;
    }
    g_ptr_array_unref (kept);
    g_strfreev (groups);
    if (changed)
        save (h);
}

double
history_boost (History *h, const gchar *id)
{
    if (!g_key_file_has_group (h->file, id))
        return 0;
    double days = (g_get_real_time () / 1000000 - last_used (h, id)) / 86400.0;
    double uses = MIN (1.0, log2 (1 + count (h, id)) / 4.0);
    return uses / (1 + days / 14.0);
}

static gint
by_boost (gconstpointer a, gconstpointer b, gpointer h)
{
    double d = history_boost (h, *(const gchar *const *) b) - history_boost (h, *(const gchar *const *) a);
    return d > 0 ? 1 : (d < 0 ? -1 : 0);
}

gchar **
history_recent (History *h, int n, const gchar *only, const gchar *skip)
{
    gchar **groups = g_key_file_get_groups (h->file, NULL);
    GPtrArray *ids = g_ptr_array_new ();
    for (gchar **id = groups; *id != NULL; id++)
        if ((only == NULL || g_str_has_prefix (*id, only)) && (skip == NULL || !g_str_has_prefix (*id, skip)))
            g_ptr_array_add (ids, *id);
    g_ptr_array_sort_with_data (ids, by_boost, h);
    GPtrArray *result = g_ptr_array_new ();
    for (guint i = 0; i < ids->len && (int) i < n; i++)
        g_ptr_array_add (result, g_strdup (g_ptr_array_index (ids, i)));
    g_ptr_array_add (result, NULL);
    g_ptr_array_unref (ids);
    g_strfreev (groups);
    return (gchar **) g_ptr_array_free (result, FALSE);
}
