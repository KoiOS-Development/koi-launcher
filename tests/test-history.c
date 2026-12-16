/*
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

/* What was used, how often: history_used (), history_boost (),
 * history_recent () and history_prune (), in a temporary $XDG_DATA_HOME. */
#include <glib/gstdio.h>
#include "koi-launcher.h"

static gchar *data_home;

static gchar *
history_path (void)
{
    return g_build_filename (data_home, "koi-launcher", "history.ini", NULL);
}

static void
check_recent (History *h, int n, const gchar *only, const gchar *skip, const gchar *const *expected)
{
    gchar **recent = history_recent (h, n, only, skip);
    g_assert_cmpstrv (recent, expected);
    g_strfreev (recent);
}

static void
test_empty (void)
{
    History *h = history_new ();
    g_assert_cmpfloat (history_boost (h, "app:firefox.desktop"), ==, 0);
    const gchar *none[] = { NULL };
    check_recent (h, 8, NULL, NULL, none);
    /* Nothing is written until something is used. */
    gchar *path = history_path ();
    g_assert_false (g_file_test (path, G_FILE_TEST_EXISTS));
    g_free (path);
    history_free (h);
}

static void
test_used (void)
{
    History *h = history_new ();
    for (int i = 0; i < 3; i++)
        history_used (h, "app:firefox.desktop");
    history_used (h, "system:lock");
    history_used (h, "emoji:🔥");
    history_used (h, "emoji:🔥");

    double firefox = history_boost (h, "app:firefox.desktop");
    double lock = history_boost (h, "system:lock");
    g_assert_cmpfloat (firefox, >, lock);
    g_assert_cmpfloat (lock, >, 0);
    /* Just used: log2 (1 + uses) / 4. */
    g_assert_cmpfloat_with_epsilon (firefox, 0.5, 0.001);
    g_assert_cmpfloat_with_epsilon (lock, 0.25, 0.001);
    g_assert_cmpfloat (history_boost (h, "app:other.desktop"), ==, 0);

    /* Most used first; n, only and skip. */
    const gchar *all[] = { "app:firefox.desktop", "emoji:🔥", "system:lock", NULL };
    check_recent (h, 8, NULL, NULL, all);
    const gchar *first[] = { "app:firefox.desktop", NULL };
    check_recent (h, 1, NULL, NULL, first);
    const gchar *emoji[] = { "emoji:🔥", NULL };
    check_recent (h, 8, "emoji:", NULL, emoji);
    const gchar *no_emoji[] = { "app:firefox.desktop", "system:lock", NULL };
    check_recent (h, 8, NULL, "emoji:", no_emoji);

    /* Saved, and read back by a new History. */
    gchar *path = history_path ();
    g_assert_true (g_file_test (path, G_FILE_TEST_IS_REGULAR));
    g_free (path);
    History *again = history_new ();
    g_assert_cmpfloat (history_boost (again, "app:firefox.desktop"), ==, firefox);
    check_recent (again, 8, NULL, NULL, all);
    history_free (again);
    history_free (h);
}

static void
test_ceiling (void)
{
    History *h = history_new ();
    for (int i = 0; i < 40; i++)
        history_used (h, "app:often.desktop");
    double boost = history_boost (h, "app:often.desktop");
    g_assert_cmpfloat (boost, <=, 1.0);
    g_assert_cmpfloat (boost, >, 0.99);
    history_free (h);
}

/* Unused for two weeks: half the boost. */
static void
test_decay (void)
{
    gchar *path = history_path ();
    gint64 now = g_get_real_time () / G_USEC_PER_SEC;
    gchar *text = g_strdup_printf ("[app:old.desktop]\ncount=15\nlast=%" G_GINT64_FORMAT "\n"
                                   "[app:new.desktop]\ncount=15\nlast=%" G_GINT64_FORMAT "\n",
                                   now - 14 * 86400, now);
    g_assert_true (g_file_set_contents (path, text, -1, NULL));
    History *h = history_new ();
    g_assert_cmpfloat_with_epsilon (history_boost (h, "app:old.desktop"), 0.5, 0.001);
    g_assert_cmpfloat_with_epsilon (history_boost (h, "app:new.desktop"), 1.0, 0.001);
    const gchar *order[] = { "app:new.desktop", "app:old.desktop", NULL };
    check_recent (h, 8, "app:", NULL, order);
    history_free (h);
    g_free (text);
    g_free (path);
}

static gboolean
not_gone (const gchar *id, gpointer gone)
{
    return g_strcmp0 (id, gone) != 0;
}

static gboolean
all_there (const gchar *id, gpointer data)
{
    return TRUE;
}

/* Gone items go, then all but the 300 most recently used. */
static void
test_prune (void)
{
    gchar *path = history_path ();
    gint64 now = g_get_real_time () / G_USEC_PER_SEC;
    GString *text = g_string_new ("# not rewritten unless something goes\n");
    g_string_append_printf (text, "[app:gone.desktop]\ncount=50\nlast=%" G_GINT64_FORMAT "\n", now);
    for (int i = 0; i < 310; i++)
        g_string_append_printf (text, "[app:%d.desktop]\ncount=1\nlast=%" G_GINT64_FORMAT "\n", i, now - i * 60);
    g_assert_true (g_file_set_contents (path, text->str, -1, NULL));

    /* Nothing gone and within the limit: the file stays as it was. */
    History *h = history_new ();
    g_assert_true (g_file_set_contents (path, "# not rewritten unless something goes\n[app:0.desktop]\ncount=1\n", -1, NULL));
    History *small = history_new ();
    history_prune (small, all_there, NULL);
    gchar *contents = NULL;
    g_assert_true (g_file_get_contents (path, &contents, NULL, NULL));
    g_assert_true (g_str_has_prefix (contents, "# not rewritten"));
    g_free (contents);

    history_prune (h, not_gone, "app:gone.desktop");
    g_assert_cmpfloat (history_boost (h, "app:gone.desktop"), ==, 0);
    g_assert_cmpfloat (history_boost (h, "app:299.desktop"), >, 0);
    g_assert_cmpfloat (history_boost (h, "app:300.desktop"), ==, 0);
    gchar **all = history_recent (h, 1000, NULL, NULL);
    g_assert_cmpuint (g_strv_length (all), ==, 300);
    g_strfreev (all);

    /* Saved. */
    History *again = history_new ();
    g_assert_cmpfloat (history_boost (again, "app:gone.desktop"), ==, 0);
    g_assert_cmpfloat (history_boost (again, "app:0.desktop"), >, 0);
    gchar **saved = history_recent (again, 1000, NULL, NULL);
    g_assert_cmpuint (g_strv_length (saved), ==, 300);
    g_strfreev (saved);
    g_string_free (text, TRUE);
    g_free (path);
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    /* Before anything asks GLib for the data directory. */
    data_home = g_dir_make_tmp ("koi-launcher-test-XXXXXX", NULL);
    g_assert_nonnull (data_home);
    g_setenv ("XDG_DATA_HOME", data_home, TRUE);
    g_assert_cmpstr (g_get_user_data_dir (), ==, data_home);

    /* In order: each test builds on the file the one before left. */
    g_test_add_func ("/history/empty", test_empty);
    g_test_add_func ("/history/used", test_used);
    g_test_add_func ("/history/ceiling", test_ceiling);
    g_test_add_func ("/history/decay", test_decay);
    g_test_add_func ("/history/prune", test_prune);
    int status = g_test_run ();

    gchar *path = history_path ();
    gchar *dir = g_path_get_dirname (path);
    g_remove (path);
    g_rmdir (dir);
    g_rmdir (data_home);
    g_free (dir);
    g_free (path);
    return status;
}
