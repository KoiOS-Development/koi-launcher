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

/* Date maths: dates_evaluate (). Run with LC_ALL=C.UTF-8 and TZ=UTC
 * (tests/meson.build), so names are English and days are 24 hours.
 * Answers that depend on today are checked against GLib's own sums. */
#include <stdio.h>
#include <stdlib.h>
#include "koi-launcher.h"

static DateAnswer *
evaluate (const gchar *query)
{
    DateAnswer *a = dates_evaluate (query);
    if (a == NULL)
        g_error ("“%s”: no answer", query);
    return a;
}

static void
check (const gchar *query, const gchar *title, const gchar *subtitle, const gchar *iso)
{
    DateAnswer *a = evaluate (query);
    g_assert_cmpstr (a->title, ==, title);
    if (subtitle != NULL)
        g_assert_cmpstr (a->subtitle, ==, subtitle);
    if (iso != NULL)
        g_assert_cmpstr (a->iso, ==, iso);
    date_answer_free (a);
}

static GDateTime *
today (void)
{
    GDateTime *now = g_date_time_new_now_local ();
    GDateTime *t = g_date_time_new_local (g_date_time_get_year (now), g_date_time_get_month (now),
                                          g_date_time_get_day_of_month (now), 0, 0, 0);
    g_date_time_unref (now);
    return t;
}

/* The answer's ISO date as a date, and the days from today to it. */
static int
days_from_today (const DateAnswer *a, GDateTime **day)
{
    int y, m, d;
    int fields = sscanf (a->iso, "%4d-%2d-%2d", &y, &m, &d);
    g_assert_cmpint (fields, ==, 3);
    *day = g_date_time_new_local (y, m, d, 0, 0, 0);
    GDateTime *t = today ();
    int days = (int) (g_date_time_difference (*day, t) / G_TIME_SPAN_DAY);
    g_date_time_unref (t);
    return days;
}

static void
test_difference (void)
{
    check ("2027-01-01 - 2026-12-25", "7 days", "Friday, 25 December 2026 to Friday, 1 January 2027", "");
    check ("2026-12-25 - 2027-01-01", "-7 days", NULL, "");
    check ("2026-03-01 - 2026-02-01", "28 days", "Sunday, 1 February 2026 to Sunday, 1 March 2026 (4 weeks)", "");
    check ("2026-12-25 - 2026-12-24", "1 day", NULL, "");
    check ("2026-12-25 - 2026-12-25", "0 days", NULL, "");
    check ("2027-01-01 - 2026-12-01", "31 days",
           "Tuesday, 1 December 2026 to Friday, 1 January 2027 (4 weeks 3 days)", "");
}

static void
test_date_forms (void)
{
    /* ISO, day first and month first, with or without the year. */
    check ("25 dec 2026 + 2 weeks", "Friday, 8 January 2027", NULL, "2027-01-08");
    check ("dec 25 2026 + 1d", "Saturday, 26 December 2026", NULL, "2026-12-26");
    check ("december 25th, 2026 + 1 day", "Saturday, 26 December 2026", NULL, "2026-12-26");
    check ("25 dec. 2026 - 1 week", "Friday, 18 December 2026", NULL, "2026-12-18");
    check ("2026-1-5 + 0 days", "Monday, 5 January 2026", NULL, "2026-01-05");
}

static void
test_arithmetic (void)
{
    check ("2026-01-31 + 1 month", "Saturday, 28 February 2026", NULL, "2026-02-28");
    check ("2024-02-29 + 1 year", "Friday, 28 February 2025", NULL, "2025-02-28");
    check ("2026-12-25 + 1 week - 2 days", "Wednesday, 30 December 2026", NULL, "2026-12-30");
    check ("2026-12-25 + 3h", "Friday, 25 December 2026, 03:00", NULL, "2026-12-25T03:00:00Z");
    check ("2026-12-25 + 90 min", "Friday, 25 December 2026, 01:30", NULL, "2026-12-25T01:30:00Z");
    /* Case and spaces don't matter. */
    check ("  2026-12-25   +  1   DAY  ", "Saturday, 26 December 2026", NULL, "2026-12-26");
}

static void
test_unix (void)
{
    check ("unix 0", "Thursday, 1 January 1970, 00:00", "Unix time 0", "1970-01-01T00:00:00Z");
    check ("@1700000000", "Tuesday, 14 November 2023, 22:13", "Unix time 1700000000", "2023-11-14T22:13:20Z");
    check ("epoch 86400", "Friday, 2 January 1970, 00:00", NULL, NULL);
    const gchar *now_words[] = { "unix", "timestamp", "epoch" };
    for (guint i = 0; i < G_N_ELEMENTS (now_words); i++) {
        DateAnswer *a = evaluate (now_words[i]);
        gint64 then = g_ascii_strtoll (a->title, NULL, 10);
        gint64 now = g_get_real_time () / G_USEC_PER_SEC;
        g_assert_cmpint (then, <=, now);
        g_assert_cmpint (now - then, <, 5);
        g_assert_cmpstr (a->subtitle, ==, "Unix time now");
        date_answer_free (a);
    }
}

static void
test_relative (void)
{
    const struct {
        const gchar *query;
        int days;
    } cases[] = {
        { "today", 0 }, { "tomorrow", 1 }, { "yesterday", -1 }, { "today + 30 days", 30 },
        { "tomorrow - 1 week", -6 }, { "in 10 days", 10 }, { "3 days ago", -3 }, { "2 weeks from now", 14 },
        { "5 days later", 5 }, { "4 days before", -4 },
    };
    for (guint i = 0; i < G_N_ELEMENTS (cases); i++) {
        DateAnswer *a = evaluate (cases[i].query);
        GDateTime *day;
        int days = days_from_today (a, &day);
        /* A test running across midnight sees a day more. */
        if (days != cases[i].days && days != cases[i].days - 1)
            g_error ("“%s”: %d days from today, expected %d", cases[i].query, days, cases[i].days);
        gchar *title = g_date_time_format (day, "%A, %-d %B %Y");
        g_assert_cmpstr (a->title, ==, title);
        g_free (title);
        g_date_time_unref (day);
        date_answer_free (a);
    }
}

static void
test_weekdays (void)
{
    const struct {
        const gchar *query;
        int weekday;   /* 1 = Monday */
        int min, max;  /* days from today */
    } cases[] = {
        { "next friday", 5, 1, 7 }, { "last monday", 1, -7, -1 }, { "this wednesday", 3, -6, 6 },
        { "next sun", 7, 1, 7 }, { "last sat", 6, -7, -1 },
    };
    for (guint i = 0; i < G_N_ELEMENTS (cases); i++) {
        DateAnswer *a = evaluate (cases[i].query);
        GDateTime *day;
        int days = days_from_today (a, &day);
        g_assert_cmpint (g_date_time_get_day_of_week (day), ==, cases[i].weekday);
        g_assert_cmpint (days, >=, cases[i].min);
        g_assert_cmpint (days, <=, cases[i].max);
        g_date_time_unref (day);
        date_answer_free (a);
    }
    g_assert_null (dates_evaluate ("next fr"));
    g_assert_null (dates_evaluate ("next week"));
}

static void
test_counting (void)
{
    GDateTime *t = today ();
    GDateTime *target = g_date_time_new_local (2030, 6, 15, 0, 0, 0);
    int days = (int) (g_date_time_difference (target, t) / G_TIME_SPAN_DAY);
    gchar *expected = g_strdup_printf ("%d day%s", days, ABS (days) == 1 ? "" : "s");
    check ("days until 2030-06-15", expected, "until Saturday, 15 June 2030", "");
    g_free (expected);

    gchar *weeks = units_format (-days / 7.0);
    expected = g_strdup_printf ("%s weeks", weeks);
    check ("weeks since 2030-06-15", expected, "since Saturday, 15 June 2030", "");
    g_free (expected);
    g_free (weeks);

    int months = (2030 - g_date_time_get_year (t)) * 12 + 6 - g_date_time_get_month (t);
    expected = g_strdup_printf ("%d month%s", months, months == 1 ? "" : "s");
    check ("months until 2030-06-15", expected, NULL, "");
    g_free (expected);

    /* Christmas is always ahead, at most a year away. */
    DateAnswer *a = evaluate ("days until christmas");
    int left = atoi (a->title);
    g_assert_cmpint (left, >=, 0);
    g_assert_cmpint (left, <=, 366);
    g_assert_true (g_str_has_prefix (a->subtitle, "until "));
    g_assert_nonnull (g_strrstr (a->subtitle, ", 25 December "));
    date_answer_free (a);

    g_date_time_unref (target);
    g_date_time_unref (t);
}

static void
test_time_zones (void)
{
    DateAnswer *a = evaluate ("time in utc");
    g_assert_cmpstr (a->subtitle, ==, "UTC · same time as here");
    g_assert_true (g_regex_match_simple ("^\\d\\d:\\d\\d, [A-Z][a-z]+day \\d{1,2} [A-Z][a-z]+$", a->title, 0, 0));
    date_answer_free (a);
    if (!g_file_test ("/usr/share/zoneinfo/tzdata.zi", G_FILE_TEST_EXISTS)) {
        g_test_skip ("no /usr/share/zoneinfo/tzdata.zi (tzdata)");
        return;
    }
    a = evaluate ("time in tokyo");
    g_assert_cmpstr (a->subtitle, ==, "Asia/Tokyo · +9 h from here");
    date_answer_free (a);
    a = evaluate ("time in new york");
    g_assert_true (g_str_has_prefix (a->subtitle, "America/New York · -"));
    date_answer_free (a);
    a = evaluate ("time in kolkata");
    g_assert_cmpstr (a->subtitle, ==, "Asia/Kolkata · +5.5 h from here");
    date_answer_free (a);
    g_assert_null (dates_evaluate ("time in atlantis"));
}

static void
test_not_dates (void)
{
    const gchar *queries[] = {
        "", "hello", "2026-12-25", "25 dec", "2026-02-31 + 1 day", "2026-13-01 + 1 day",
        "today + 3 parsecs", "in 3 parsecs", "1 + 2", "5 km in mi", "unix 1234567890123",
    };
    for (guint i = 0; i < G_N_ELEMENTS (queries); i++) {
        DateAnswer *a = dates_evaluate (queries[i]);
        if (a != NULL)
            g_error ("“%s”: expected no answer, got %s", queries[i], a->title);
    }
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/dates/difference", test_difference);
    g_test_add_func ("/dates/date-forms", test_date_forms);
    g_test_add_func ("/dates/arithmetic", test_arithmetic);
    g_test_add_func ("/dates/unix", test_unix);
    g_test_add_func ("/dates/relative", test_relative);
    g_test_add_func ("/dates/weekdays", test_weekdays);
    g_test_add_func ("/dates/counting", test_counting);
    g_test_add_func ("/dates/time-zones", test_time_zones);
    g_test_add_func ("/dates/not-dates", test_not_dates);
    return g_test_run ();
}
