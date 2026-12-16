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

/* The match tiers of fuzzy_score (): exact > prefix > word prefix >
 * substring > subsequence > none. */
#include "koi-launcher.h"

static void
test_exact (void)
{
    g_assert_cmpfloat (fuzzy_score ("firefox", "firefox"), ==, 1.0);
    /* Case and accents fold. */
    g_assert_cmpfloat (fuzzy_score ("FIREFOX", "Firefox"), ==, 1.0);
    g_assert_cmpfloat (fuzzy_score ("ÉCOLE", "école"), ==, 1.0);
}

static void
test_prefix (void)
{
    double s = fuzzy_score ("fire", "Firefox");
    g_assert_cmpfloat_with_epsilon (s, 0.9 + 0.05 * 4 / 7, 1e-9);
    /* A longer prefix of the same text scores higher. */
    g_assert_cmpfloat (fuzzy_score ("firef", "Firefox"), >, s);
}

static void
test_word_prefix (void)
{
    g_assert_cmpfloat (fuzzy_score ("code", "Visual Studio Code"), ==, 0.8);
    /* After any separator: - _ . / ( */
    g_assert_cmpfloat (fuzzy_score ("term", "xfce4-terminal"), ==, 0.8);
    g_assert_cmpfloat (fuzzy_score ("desktop", "org.xfce.desktop"), ==, 0.8);
    g_assert_cmpfloat (fuzzy_score ("bin", "/usr/bin"), ==, 0.8);
    g_assert_cmpfloat (fuzzy_score ("beta", "Firefox (Beta)"), ==, 0.8);
}

static void
test_substring (void)
{
    g_assert_cmpfloat (fuzzy_score ("efo", "Firefox"), ==, 0.6);
    /* One letter inside a word is noise. */
    g_assert_cmpfloat (fuzzy_score ("i", "Firefox"), ==, 0);
}

static void
test_subsequence (void)
{
    double s = fuzzy_score ("vsc", "Visual Studio Code");
    g_assert_cmpfloat (s, >, 0.15);
    g_assert_cmpfloat (s, <, 0.6);
    /* Letters starting words score higher than letters inside them. */
    g_assert_cmpfloat (fuzzy_score ("vsc", "Visual Studio Code"), >, fuzzy_score ("vsc", "vxsxc"));
    /* Spaces in the query are skipped. */
    g_assert_cmpfloat (fuzzy_score ("v s", "Visual Studio"), >, 0);
    /* One letter is never a subsequence match. */
    g_assert_cmpfloat (fuzzy_score ("x", "Firefox"), ==, 0);
}

static void
test_no_match (void)
{
    g_assert_cmpfloat (fuzzy_score ("chrome", "Firefox"), ==, 0);
    g_assert_cmpfloat (fuzzy_score ("xof", "Firefox"), ==, 0);
    g_assert_cmpfloat (fuzzy_score ("", "Firefox"), ==, 0);
    g_assert_cmpfloat (fuzzy_score ("fire", ""), ==, 0);
}

static void
test_tiers (void)
{
    const gchar *text = "Visual Studio Code";
    double exact = fuzzy_score ("visual studio code", text);
    double prefix = fuzzy_score ("visual", text);
    double word = fuzzy_score ("studio", text);
    double substring = fuzzy_score ("isual", text);
    double subsequence = fuzzy_score ("vsc", text);
    g_assert_cmpfloat (exact, >, prefix);
    g_assert_cmpfloat (prefix, >, word);
    g_assert_cmpfloat (word, >, substring);
    g_assert_cmpfloat (substring, >, subsequence);
    g_assert_cmpfloat (subsequence, >, 0);
}

static void
test_folded (void)
{
    const gchar *pairs[][2] = {
        { "fire", "Firefox" }, { "code", "Visual Studio Code" }, { "vsc", "Visual Studio Code" },
        { "x", "Firefox" }, { "ÉCOLE", "école" },
    };
    for (guint i = 0; i < G_N_ELEMENTS (pairs); i++) {
        gchar *q = g_utf8_casefold (pairs[i][0], -1), *t = g_utf8_casefold (pairs[i][1], -1);
        g_assert_cmpfloat (fuzzy_score_folded (q, t), ==, fuzzy_score (pairs[i][0], pairs[i][1]));
        g_free (q);
        g_free (t);
    }
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/fuzzy/exact", test_exact);
    g_test_add_func ("/fuzzy/prefix", test_prefix);
    g_test_add_func ("/fuzzy/word-prefix", test_word_prefix);
    g_test_add_func ("/fuzzy/substring", test_substring);
    g_test_add_func ("/fuzzy/subsequence", test_subsequence);
    g_test_add_func ("/fuzzy/no-match", test_no_match);
    g_test_add_func ("/fuzzy/tiers", test_tiers);
    g_test_add_func ("/fuzzy/folded", test_folded);
    return g_test_run ();
}
