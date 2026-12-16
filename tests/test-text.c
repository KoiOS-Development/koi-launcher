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

/* Cutting long text by characters, in any script: note titles and the
 * file preview. Run under AddressSanitizer to catch reads past the end. */
#include <glib/gstdio.h>

#include "koi-launcher.h"

/* n copies of a character (UTF-8, any length). A new string. */
static gchar *
repeat (const gchar *c, guint n)
{
    GString *s = g_string_new (NULL);
    for (guint i = 0; i < n; i++)
        g_string_append (s, c);
    return g_string_free (s, FALSE);
}

static void
test_utf8_cut (void)
{
    const gchar *ascii = "hello";
    g_assert_true (utf8_cut (ascii, 0) == ascii);
    g_assert_true (utf8_cut (ascii, 3) == ascii + 3);
    g_assert_true (utf8_cut (ascii, 5) == ascii + 5);
    g_assert_true (utf8_cut (ascii, 120) == ascii + 5);

    /* By characters, whatever their length in bytes. */
    const gchar *mixed = "a中😀b";    /* 1 + 3 + 4 + 1 bytes */
    g_assert_true (utf8_cut (mixed, 1) == mixed + 1);
    g_assert_true (utf8_cut (mixed, 2) == mixed + 4);
    g_assert_true (utf8_cut (mixed, 3) == mixed + 8);
    g_assert_true (utf8_cut (mixed, 4) == mixed + 9);
    g_assert_true (utf8_cut (mixed, 120) == mixed + 9);

    /* Shorter than the cut: the end, not past it. */
    gchar *cjk = repeat ("中", 70);
    g_assert_true (utf8_cut (cjk, 120) == cjk + strlen (cjk));
    g_free (cjk);

    /* A character cut off by the end of the text (invalid UTF-8): a lead
     * byte promising three bytes, then the nul. */
    const gchar *broken = "ab\xe4";
    g_assert_true (utf8_cut (broken, 120) == broken + 3);
    g_assert_true (utf8_cut ("", 10) != NULL);
}

static void
test_make_valid (void)
{
    gchar *text = g_strdup ("caf\xe9 au lait");    /* Latin-1 é */
    make_valid_utf8 (&text);
    g_assert_true (g_utf8_validate (text, -1, NULL));
    g_assert_cmpstr (text, ==, "caf\xef\xbf\xbd au lait");    /* U+FFFD */
    g_free (text);

    text = g_strdup ("中文 is fine");
    const gchar *before = text;
    make_valid_utf8 (&text);
    g_assert_true (text == before);
    g_free (text);
}

static void
check_title (const gchar *c, guint n, glong expected_chars)
{
    gchar *text = repeat (c, n);
    gchar *title = note_title_of (text);
    g_assert_true (g_utf8_validate (title, -1, NULL));
    g_assert_cmpint (g_utf8_strlen (title, -1), ==, expected_chars);
    g_assert_true (g_str_has_prefix (text, title));
    g_free (title);
    g_free (text);
}

static void
test_note_title (void)
{
    /* Short lines stay whole, in any script: 70 CJK characters are 210
     * bytes but far from the 200-character limit. */
    check_title ("a", 70, 70);
    check_title ("中", 70, 70);
    check_title ("😀", 70, 70);
    check_title ("中", 200, 200);
    /* Longer than 200 characters: cut at 120. */
    check_title ("a", 300, 120);
    check_title ("中", 201, 120);
    check_title ("😀", 250, 120);

    gchar *title = note_title_of ("\n  \n## Groceries\n- milk");
    g_assert_cmpstr (title, ==, "Groceries");
    g_free (title);
    title = note_title_of ("");
    g_assert_cmpstr (title, ==, "Untitled Note");
    g_free (title);
}

/* The preview of a file holding these lines. */
static gchar *
head_of (const gchar *contents)
{
    gchar *path = NULL;
    GError *error = NULL;
    int fd = g_file_open_tmp ("koi-launcher-test-XXXXXX.txt", &path, &error);
    g_assert_no_error (error);
    close (fd);
    g_file_set_contents (path, contents, -1, &error);
    g_assert_no_error (error);
    GFile *file = g_file_new_for_path (path);
    gchar *head = file_text_head (file);
    g_object_unref (file);
    g_unlink (path);
    g_free (path);
    return head;
}

static void
check_head_line (const gchar *c, guint n, glong expected_chars)
{
    gchar *line = repeat (c, n);
    gchar *head = head_of (line);
    g_assert_true (g_utf8_validate (head, -1, NULL));
    g_assert_true (g_str_has_suffix (head, "\n"));
    head[strlen (head) - 1] = '\0';
    g_assert_cmpint (g_utf8_strlen (head, -1), ==, expected_chars);
    g_assert_true (g_str_has_prefix (line, head));
    g_free (head);
    g_free (line);
}

static void
test_file_head (void)
{
    /* 134 CJK characters are 402 bytes, under the 400-character limit. */
    check_head_line ("a", 134, 134);
    check_head_line ("中", 134, 134);
    check_head_line ("😀", 134, 134);
    check_head_line ("中", 400, 400);
    /* Longer than 400 characters: cut at 300. */
    check_head_line ("a", 500, 300);
    check_head_line ("中", 401, 300);
    check_head_line ("😀", 500, 300);

    gchar *head = head_of ("one\ntwo\n");
    g_assert_cmpstr (head, ==, "one\ntwo\n");
    g_free (head);
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/text/utf8-cut", test_utf8_cut);
    g_test_add_func ("/text/make-valid", test_make_valid);
    g_test_add_func ("/text/note-title", test_note_title);
    g_test_add_func ("/text/file-head", test_file_head);
    return g_test_run ();
}
