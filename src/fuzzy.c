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

/* Match scores in [0, 1]; 0 means no match. Tiers, best first: exact,
 * prefix, word prefix ("code" in "Visual Studio Code"), substring, then
 * subsequence ("vsc"), scored by how many query letters start words or
 * follow the previous match. */
#include <string.h>
#include "koi-launcher.h"

double
fuzzy_score (const gchar *query, const gchar *text)
{
    gchar *q = g_utf8_casefold (query, -1), *t = g_utf8_casefold (text, -1);
    double score = fuzzy_score_folded (q, t);
    g_free (q);
    g_free (t);
    return score;
}

static gboolean
is_separator (gchar c)
{
    return c == ' ' || c == '-' || c == '_' || c == '.' || c == '/' || c == '(';
}

double
fuzzy_score_folded (const gchar *q, const gchar *t)
{
    if (*q == '\0' || *t == '\0')
        return 0;

    if (strcmp (t, q) == 0)
        return 1.0;
    size_t q_len = strlen (q), t_len = strlen (t);
    if (g_str_has_prefix (t, q))
        return 0.9 + 0.05 * (double) q_len / (double) t_len;
    const gchar *found = strstr (t, q);
    if (found != NULL && found > t) {
        if (is_separator (found[-1]))
            return 0.8;
        /* "f" inside any word is noise. */
        return g_utf8_strlen (q, -1) >= 2 ? 0.6 : 0;
    }

    glong qn, tn;
    gunichar *qc = g_utf8_to_ucs4_fast (q, -1, &qn);
    if (qn < 2) {
        g_free (qc);
        return 0;
    }
    gunichar *tc = g_utf8_to_ucs4_fast (t, -1, &tn);
    double bonus = 0;
    glong ti = 0, last = -2;
    double score = -1;
    for (glong i = 0; i < qn; i++) {
        gunichar c = qc[i];
        if (c == ' ')
            continue;
        while (ti < tn && tc[ti] != c)
            ti++;
        if (ti == tn) {
            score = 0;
            break;
        }
        if (ti == 0 || !g_unichar_isalnum (tc[ti - 1]))
            bonus += 1.0;
        else if (ti == last + 1)
            bonus += 0.5;
        last = ti;
        ti++;
    }
    if (score < 0)
        score = 0.15 + 0.4 * bonus / qn;
    g_free (qc);
    g_free (tc);
    return score;
}
