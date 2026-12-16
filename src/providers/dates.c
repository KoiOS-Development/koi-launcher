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

/* Date maths in the calculator:
 *   today + 30 days, now - 3h, tomorrow, 25 dec + 2 weeks
 *   in 10 days, 3 weeks ago, 2 months from now
 *   next friday, last monday
 *   days until christmas, weeks since 2026-01-01
 *   2027-01-01 - today            (difference in days)
 *   time in tokyo                 (any city in the tz database)
 *   unix, unix 1700000000         (Unix timestamps)
 * A date is today, now, tomorrow, yesterday, YYYY-MM-DD, "25 dec [2026]",
 * "dec 25 [2026]", christmas or new year. */
#include <stdlib.h>
#include <string.h>
#include "koi-launcher.h"

static const gchar *const MONTHS[] = { "jan", "feb", "mar", "apr", "may", "jun",
                                       "jul", "aug", "sep", "oct", "nov", "dec" };
static const gchar *const WEEKDAYS[] = { "monday", "tuesday", "wednesday", "thursday",
                                         "friday", "saturday", "sunday" };

static GDateTime *parse_date (const gchar *text);
static GDateTime *shift (GDateTime *t, int sign, const gchar *amount);
static gboolean is_timed (const gchar *amount);
static gchar *long_date (GDateTime *t, gboolean with_time);
static gchar *relative_note (GDateTime *day, GDateTime *today);
static gchar *weeks_note (int days);
static gchar *span_text (const gchar *unit, GTimeSpan span, int days, GDateTime *target, GDateTime *today);
static gchar *find_zone (const gchar *place);

/* The patterns are compiled once, like Vala's regex literals. */
static GRegex *
regex (const gchar *pattern)
{
    static GHashTable *cache = NULL;
    if (cache == NULL)
        cache = g_hash_table_new (g_str_hash, g_str_equal);
    GRegex *r = g_hash_table_lookup (cache, pattern);
    if (r == NULL) {
        r = g_regex_new (pattern, 0, 0, NULL);
        g_hash_table_insert (cache, (gpointer) pattern, r);
    }
    return r;
}

/* m may be NULL; if not, it must be freed even without a match. */
static gboolean
matches (const gchar *pattern, const gchar *text, GMatchInfo **m)
{
    return g_regex_match (regex (pattern), text, 0, m);
}

/* Every old in s replaced by new (s itself if either is empty). */
static gchar *
replace (const gchar *s, const gchar *old, const gchar *new)
{
    GString *str = g_string_new (s);
    if (*s != '\0' && *old != '\0' && strcmp (old, new) != 0)
        g_string_replace (str, old, new, 0);
    return g_string_free (str, FALSE);
}

static gchar *
strip (const gchar *s)
{
    return g_strstrip (g_strdup (s));
}

/* Takes the strings. */
static DateAnswer *
answer (gchar *title, gchar *subtitle, gchar *iso)
{
    DateAnswer *a = g_new0 (DateAnswer, 1);
    a->title = title;
    a->subtitle = subtitle;
    a->iso = iso;
    return a;
}

void
date_answer_free (DateAnswer *a)
{
    if (a == NULL)
        return;
    g_free (a->title);
    g_free (a->subtitle);
    g_free (a->iso);
    g_free (a);
}

/* The local time zone, for the query being answered. GLib finds out the
 * local zone again for every local date it makes (it reads /etc/localtime
 * unless TZ is set), so dates_evaluate () looks it up once for all of them. */
static GTimeZone *local_zone;

/* ---- the forms ---- */

static DateAnswer *
timestamp (const gchar *q)
{
    if (strcmp (q, "unix") == 0 || strcmp (q, "timestamp") == 0 || strcmp (q, "epoch") == 0) {
        g_autoptr (GDateTime) now = g_date_time_new_now (local_zone);
        return answer (g_strdup_printf ("%" G_GINT64_FORMAT, g_date_time_to_unix (now)),
                       g_strdup ("Unix time now"), g_strdup (""));
    }
    g_autoptr (GMatchInfo) m = NULL;
    if (matches ("^(?:unix|timestamp|epoch|@) ?(\\d{1,12})$", q, &m)) {
        g_autofree gchar *digits = g_match_info_fetch (m, 1);
        g_autoptr (GDateTime) utc = g_date_time_new_from_unix_utc (g_ascii_strtoll (digits, NULL, 0));
        if (utc == NULL)
            return NULL;
        g_autoptr (GDateTime) t = g_date_time_to_timezone (utc, local_zone);
        if (t == NULL)
            return NULL;
        return answer (long_date (t, TRUE), g_strdup_printf ("Unix time %s", digits),
                       g_date_time_format_iso8601 (t));
    }
    return NULL;
}

static DateAnswer *
time_in (const gchar *q)
{
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(?:time|date) in (.+)$", q, &m))
        return NULL;
    g_autofree gchar *fetched = g_match_info_fetch (m, 1);
    g_autofree gchar *place = strip (fetched);
    g_autofree gchar *zone = find_zone (place);
    if (zone == NULL)
        return NULL;
    GTimeZone *tz = g_time_zone_new_identifier (zone);
    if (tz == NULL)
        return NULL;
    g_autoptr (GDateTime) t = g_date_time_new_now (tz);
    g_time_zone_unref (tz);
    g_autoptr (GDateTime) here = g_date_time_new_now (local_zone);
    double hours = (g_date_time_get_utc_offset (t) - g_date_time_get_utc_offset (here))
                   / (double) G_TIME_SPAN_HOUR;
    gchar *diff;
    if (hours == 0) {
        diff = g_strdup ("same time as here");
    } else {
        g_autofree gchar *number = units_format (hours);
        diff = g_strdup_printf ("%s%s h from here", hours > 0 ? "+" : "", number);
    }
    g_autofree gchar *zone_name = replace (zone, "_", " ");
    DateAnswer *a = answer (g_date_time_format (t, "%H:%M, %A %-d %B"),
                            g_strdup_printf ("%s · %s", zone_name, diff),
                            g_date_time_format_iso8601 (t));
    g_free (diff);
    return a;
}

/* "days until christmas", "weeks since 2026-01-01" */
static DateAnswer *
count (const gchar *q)
{
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(days?|weeks?|months?|hours?) (until|till|to|since|from) (.+)$", q, &m))
        return NULL;
    g_autofree gchar *unit = g_match_info_fetch (m, 1);
    g_autofree gchar *direction = g_match_info_fetch (m, 2);
    g_autofree gchar *date = g_match_info_fetch (m, 3);
    GDateTime *target = parse_date (date);
    if (target == NULL)
        return NULL;
    gboolean until = strcmp (direction, "since") != 0 && strcmp (direction, "from") != 0;
    g_autoptr (GDateTime) now = g_date_time_new_now (local_zone);
    g_autoptr (GDateTime) today = g_date_time_new (local_zone, g_date_time_get_year (now),
        g_date_time_get_month (now), g_date_time_get_day_of_month (now), 0, 0, 0);
    if (until && g_str_has_prefix (unit, "day") && g_date_time_compare (target, today) < 0
        && !matches ("\\d{4}", date, NULL)) {
        /* "christmas" after christmas: next one */
        GDateTime *next = g_date_time_add_years (target, 1);
        g_date_time_unref (target);
        target = next;
    }
    GDateTime *from = g_str_has_prefix (unit, "hour") ? now : today;
    GTimeSpan span = until ? g_date_time_difference (target, from)
                           : g_date_time_difference (from, target);
    int days = until ? calendar_days_between (today, target) : calendar_days_between (target, today);
    g_autofree gchar *when = long_date (target, FALSE);
    DateAnswer *a = answer (span_text (unit, span, days, target, today),
                            g_strdup_printf ("%s %s", until ? "until" : "since", when),
                            g_strdup (""));
    if (target != NULL)
        g_date_time_unref (target);
    return a;
}

/* "2027-01-01 - today" */
static DateAnswer *
difference (const gchar *q)
{
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(.+?) - (.+)$", q, &m))
        return NULL;
    g_autofree gchar *first = g_match_info_fetch (m, 1);
    g_autofree gchar *second = g_match_info_fetch (m, 2);
    g_autoptr (GDateTime) a = parse_date (first);
    g_autoptr (GDateTime) b = parse_date (second);
    if (a == NULL || b == NULL)
        return NULL;
    int days = calendar_days_between (b, a);
    g_autofree gchar *from = long_date (b, FALSE);
    g_autofree gchar *to = long_date (a, FALSE);
    g_autofree gchar *note = weeks_note (days);
    return answer (g_strdup_printf ("%d day%s", days, ABS (days) == 1 ? "" : "s"),
                   g_strdup_printf ("%s to %s%s", from, to, note), g_strdup (""));
}

/* "in 10 days", "3 weeks ago", "2 months from now" */
static DateAnswer *
relative (const gchar *q)
{
    g_autoptr (GMatchInfo) m = NULL;
    g_autoptr (GMatchInfo) m2 = NULL;
    int sign;
    g_autofree gchar *amount = NULL;
    if (matches ("^in (\\d+ ?[a-z]+)$", q, &m)) {
        sign = 1;
        amount = g_match_info_fetch (m, 1);
    } else if (matches ("^(\\d+ ?[a-z]+) (ago|from now|later|before|after)$", q, &m2)) {
        g_autofree gchar *direction = g_match_info_fetch (m2, 2);
        sign = strcmp (direction, "ago") == 0 || strcmp (direction, "before") == 0 ? -1 : 1;
        amount = g_match_info_fetch (m2, 1);
    } else {
        return NULL;
    }
    g_autoptr (GDateTime) now = g_date_time_new_now (local_zone);
    g_autoptr (GDateTime) t = shift (now, sign, amount);
    if (t == NULL)
        return NULL;
    gboolean timed = is_timed (amount);
    return answer (long_date (t, timed), g_strdup (q),
                   timed ? g_date_time_format_iso8601 (t) : g_date_time_format (t, "%Y-%m-%d"));
}

static int
weekday_number (const gchar *name)
{
    if (strlen (name) < 3)
        return 0;
    for (guint i = 0; i < G_N_ELEMENTS (WEEKDAYS); i++)
        if (g_str_has_prefix (WEEKDAYS[i], name))
            return i + 1;
    return 0;
}

static GDateTime *
midnight (GDateTime *t)
{
    return g_date_time_new (local_zone, g_date_time_get_year (t), g_date_time_get_month (t),
                            g_date_time_get_day_of_month (t), 0, 0, 0);
}

static GDateTime *
today_midnight (void)
{
    g_autoptr (GDateTime) now = g_date_time_new_now (local_zone);
    return midnight (now);
}

/* "next friday", "last monday" */
static DateAnswer *
weekday (const gchar *q)
{
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(next|last|this) ([a-z]+)$", q, &m))
        return NULL;
    g_autofree gchar *which = g_match_info_fetch (m, 1);
    g_autofree gchar *name = g_match_info_fetch (m, 2);
    int day = weekday_number (name);
    if (day == 0)
        return NULL;
    g_autoptr (GDateTime) today = today_midnight ();
    int delta = day - g_date_time_get_day_of_week (today);
    if (strcmp (which, "last") == 0)
        delta = delta >= 0 ? delta - 7 : delta;
    else if (strcmp (which, "next") == 0)
        delta = delta <= 0 ? delta + 7 : delta;
    g_autoptr (GDateTime) t = g_date_time_add_days (today, delta);
    return answer (long_date (t, FALSE), relative_note (t, today), g_date_time_format (t, "%Y-%m-%d"));
}

/* "today + 30 days", "now - 3h", "tomorrow", "25 dec + 2 weeks" */
static DateAnswer *
arithmetic (const gchar *q)
{
    static const gchar *const WORDS[] = { "today", "now", "tomorrow", "yesterday", "christmas", "new year" };
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(.+?)((?: ?[+-] ?\\d+ ?[a-z]+)*)$", q, &m))
        return NULL;
    g_autofree gchar *fetched = g_match_info_fetch (m, 1);
    g_autofree gchar *start = strip (fetched);
    GDateTime *t = parse_date (start);
    if (t == NULL)
        return NULL;
    g_autofree gchar *steps = g_match_info_fetch (m, 2);
    /* A bare date is only worth showing for the words. */
    gboolean word = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS (WORDS); i++)
        if (strcmp (start, WORDS[i]) == 0)
            word = TRUE;
    if (strcmp (steps, "") == 0 && !word) {
        g_date_time_unref (t);
        return NULL;
    }
    gboolean timed = strcmp (start, "now") == 0;
    g_autoptr (GMatchInfo) s = NULL;
    g_regex_match (regex ("([+-]) ?(\\d+ ?[a-z]+)"), steps, 0, &s);
    while (g_match_info_matches (s)) {
        g_autofree gchar *sign = g_match_info_fetch (s, 1);
        g_autofree gchar *amount = g_match_info_fetch (s, 2);
        GDateTime *next = shift (t, strcmp (sign, "+") == 0 ? 1 : -1, amount);
        g_date_time_unref (t);
        t = next;
        if (t == NULL)
            return NULL;
        timed = timed || is_timed (amount);
        GError *error = NULL;
        g_match_info_next (s, &error);
        if (error != NULL) {
            g_error_free (error);
            g_date_time_unref (t);
            return NULL;
        }
    }
    g_autoptr (GDateTime) today = today_midnight ();
    g_autoptr (GDateTime) day = midnight (t);
    DateAnswer *a = answer (long_date (t, timed), relative_note (day, today),
                            timed ? g_date_time_format_iso8601 (t) : g_date_time_format (t, "%Y-%m-%d"));
    g_date_time_unref (t);
    return a;
}

DateAnswer *
dates_evaluate (const gchar *query)
{
    gchar *stripped = strip (query);
    gchar *q = g_utf8_strdown (stripped, -1);
    g_free (stripped);
    while (strstr (q, "  ") != NULL) {
        gchar *shorter = replace (q, "  ", " ");
        g_free (q);
        q = shorter;
    }
    local_zone = g_time_zone_new_local ();
    DateAnswer *a = timestamp (q);
    if (a == NULL)
        a = time_in (q);
    if (a == NULL)
        a = count (q);
    if (a == NULL)
        a = difference (q);
    if (a == NULL)
        a = relative (q);
    if (a == NULL)
        a = weekday (q);
    if (a == NULL)
        a = arithmetic (q);
    g_clear_pointer (&local_zone, g_time_zone_unref);
    g_free (q);
    return a;
}

/* ---- pieces ---- */

static GDateTime *
make (int year, int month, int day)
{
    if (month < 1 || month > 12 || day < 1 || day > 31 || year < 1 || year > 9999)
        return NULL;
    return g_date_time_new (local_zone, year, month, day, 0, 0, 0);
}

static GDateTime *
next_yearly (GDateTime *today, int month, int day)
{
    GDateTime *t = g_date_time_new (local_zone, g_date_time_get_year (today), month, day, 0, 0, 0);
    if (g_date_time_compare (t, today) < 0) {
        GDateTime *next = g_date_time_add_years (t, 1);
        g_date_time_unref (t);
        return next;
    }
    return t;
}

static int
month_number (const gchar *name)
{
    if (strlen (name) < 3)
        return 0;
    for (guint i = 0; i < G_N_ELEMENTS (MONTHS); i++)
        if (g_str_has_prefix (name, MONTHS[i]))
            return i + 1;
    return 0;
}

/* "25 dec [2026]" or "dec 25 [2026]": the groups holding the day, the
 * month's name and the optional year. */
static GDateTime *
day_month_year (GMatchInfo *m, int day_group, int month_group, GDateTime *today)
{
    g_autofree gchar *month_name = g_match_info_fetch (m, month_group);
    g_autofree gchar *year_text = g_match_info_fetch (m, 3);
    g_autofree gchar *day_text = g_match_info_fetch (m, day_group);
    int month = month_number (month_name);
    int year = year_text != NULL && strcmp (year_text, "") != 0 ? atoi (year_text) : g_date_time_get_year (today);
    return month > 0 ? make (year, month, atoi (day_text)) : NULL;
}

/* A new ref, or NULL. */
static GDateTime *
parse_date (const gchar *text)
{
    g_autofree gchar *s = strip (text);
    g_autoptr (GDateTime) now = g_date_time_new_now (local_zone);
    g_autoptr (GDateTime) today = midnight (now);
    if (strcmp (s, "now") == 0)
        return g_date_time_ref (now);
    if (strcmp (s, "today") == 0)
        return g_date_time_ref (today);
    if (strcmp (s, "tomorrow") == 0)
        return g_date_time_add_days (today, 1);
    if (strcmp (s, "yesterday") == 0)
        return g_date_time_add_days (today, -1);
    if (strcmp (s, "christmas") == 0 || strcmp (s, "xmas") == 0)
        return next_yearly (today, 12, 25);
    if (strcmp (s, "new year") == 0 || strcmp (s, "new years") == 0 || strcmp (s, "new year's") == 0)
        return next_yearly (today, 1, 1);
    g_autoptr (GMatchInfo) iso = NULL;
    if (matches ("^(\\d{4})-(\\d{1,2})-(\\d{1,2})$", s, &iso)) {
        g_autofree gchar *year = g_match_info_fetch (iso, 1);
        g_autofree gchar *month = g_match_info_fetch (iso, 2);
        g_autofree gchar *day = g_match_info_fetch (iso, 3);
        return make (atoi (year), atoi (month), atoi (day));
    }
    g_autoptr (GMatchInfo) day_first = NULL;
    if (matches ("^(\\d{1,2}) ([a-z]+)\\.?,? ?(\\d{4})?$", s, &day_first))
        return day_month_year (day_first, 1, 2, today);
    g_autoptr (GMatchInfo) month_first = NULL;
    if (matches ("^([a-z]+)\\.? (\\d{1,2})(?:st|nd|rd|th)?,? ?(\\d{4})?$", s, &month_first))
        return day_month_year (month_first, 2, 1, today);
    return NULL;
}

/* "30 days", "3h", "2 weeks", "1 month", "5 min". A new ref, or NULL. */
static GDateTime *
shift (GDateTime *t, int sign, const gchar *amount)
{
    static const gchar *const DAYS[] = { "d", "day", "days", NULL };
    static const gchar *const WEEKS[] = { "w", "wk", "wks", "week", "weeks", NULL };
    static const gchar *const MONTHS_[] = { "mo", "mon", "month", "months", NULL };
    static const gchar *const YEARS[] = { "y", "yr", "yrs", "year", "years", NULL };
    static const gchar *const HOURS[] = { "h", "hr", "hrs", "hour", "hours", NULL };
    static const gchar *const MINUTES[] = { "m", "min", "mins", "minute", "minutes", NULL };
    g_autoptr (GMatchInfo) m = NULL;
    if (!matches ("^(\\d+) ?([a-z]+)$", amount, &m))
        return NULL;
    g_autofree gchar *number = g_match_info_fetch (m, 1);
    g_autofree gchar *unit = g_match_info_fetch (m, 2);
    int n = sign * atoi (number);
    if (g_strv_contains (DAYS, unit))
        return g_date_time_add_days (t, n);
    if (g_strv_contains (WEEKS, unit))
        return g_date_time_add_weeks (t, n);
    if (g_strv_contains (MONTHS_, unit))
        return g_date_time_add_months (t, n);
    if (g_strv_contains (YEARS, unit))
        return g_date_time_add_years (t, n);
    if (g_strv_contains (HOURS, unit))
        return g_date_time_add_hours (t, n);
    if (g_strv_contains (MINUTES, unit))
        return g_date_time_add_minutes (t, n);
    return NULL;
}

static gboolean
is_timed (const gchar *amount)
{
    return matches ("^\\d+ ?(h|hrs?|hours?|m|mins?|minutes?)$", amount, NULL);
}

static gchar *
long_date (GDateTime *t, gboolean with_time)
{
    return g_date_time_format (t, with_time ? "%A, %-d %B %Y, %H:%M" : "%A, %-d %B %Y");
}

static gchar *
relative_note (GDateTime *day, GDateTime *today)
{
    int days = calendar_days_between (today, day);
    if (days == 0)
        return g_strdup ("today");
    if (days == 1)
        return g_strdup ("tomorrow");
    if (days == -1)
        return g_strdup ("yesterday");
    g_autofree gchar *note = weeks_note (days);
    return days > 0 ? g_strdup_printf ("in %d days%s", days, note)
                    : g_strdup_printf ("%d days ago%s", -days, note);
}

static gchar *
weeks_note (int days)
{
    int d = ABS (days);
    if (d < 14)
        return g_strdup ("");
    return d % 7 == 0 ? g_strdup_printf (" (%d weeks)", d / 7)
                      : g_strdup_printf (" (%d weeks %d days)", d / 7, d % 7);
}

static gchar *
span_text (const gchar *unit, GTimeSpan span, int days, GDateTime *target, GDateTime *today)
{
    /* Hours are real time (span); days and weeks count calendar days. */
    if (g_str_has_prefix (unit, "hour")) {
        int h = (int) (span / G_TIME_SPAN_HOUR);
        return g_strdup_printf ("%d hour%s", h, ABS (h) == 1 ? "" : "s");
    }
    if (g_str_has_prefix (unit, "week")) {
        g_autofree gchar *weeks = units_format (days / 7.0);
        return g_strdup_printf ("%s weeks", weeks);
    }
    if (g_str_has_prefix (unit, "month")) {
        int months = (g_date_time_get_year (target) - g_date_time_get_year (today)) * 12
                     + g_date_time_get_month (target) - g_date_time_get_month (today);
        return g_strdup_printf ("%d month%s", ABS (months), ABS (months) == 1 ? "" : "s");
    }
    return g_strdup_printf ("%d day%s", days, ABS (days) == 1 ? "" : "s");
}

/* "tokyo" → Asia/Tokyo, "new york" → America/New_York, "utc" → UTC.
 * A new string, or NULL. */
static gchar *
find_zone (const gchar *place)
{
    g_autofree gchar *underscored = replace (place, " ", "_");
    g_autofree gchar *wanted = g_utf8_strdown (underscored, -1);
    if (strcmp (wanted, "utc") == 0 || strcmp (wanted, "gmt") == 0)
        return g_strdup ("UTC");
    g_autofree gchar *text = NULL;
    if (!g_file_get_contents ("/usr/share/zoneinfo/tzdata.zi", &text, NULL, NULL))
        return NULL;
    /* Zone and link lines: "Z Asia/Tokyo ...", "L Asia/Kolkata Asia/Calcutta". */
    g_auto (GStrv) lines = g_strsplit (text, "\n", 0);
    for (int i = 0; lines[i] != NULL; i++) {
        g_auto (GStrv) parts = g_strsplit (lines[i], " ", 0);
        guint n = g_strv_length (parts);
        const gchar *name = NULL;
        if (n >= 2 && strcmp (parts[0], "Z") == 0)
            name = parts[1];
        else if (n >= 3 && strcmp (parts[0], "L") == 0)
            name = parts[2];
        if (name == NULL)
            continue;
        const gchar *slash = strrchr (name, '/');
        g_autofree gchar *city = g_utf8_strdown (slash != NULL ? slash + 1 : name, -1);
        g_autofree gchar *name_down = g_utf8_strdown (name, -1);
        if (strcmp (city, wanted) == 0 || strcmp (name_down, wanted) == 0)
            return g_strdup (name);
    }
    return NULL;
}
