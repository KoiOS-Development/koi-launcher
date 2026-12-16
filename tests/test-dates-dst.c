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

/* Day counts across daylight saving changes. Run with TZ=Europe/Berlin
 * (tests/meson.build): there 29 March 2026 has 23 hours and 25 October
 * 2026 has 25, so dividing a time span by 24 hours goes wrong. */
#include "koi-launcher.h"

static void
check (const gchar *query, const gchar *title)
{
    DateAnswer *a = dates_evaluate (query);
    if (a == NULL)
        g_error ("“%s”: no answer", query);
    if (g_strcmp0 (a->title, title) != 0)
        g_error ("“%s”: expected %s, got %s", query, title, a->title);
    date_answer_free (a);
}

static gboolean
have_berlin (void)
{
    if (g_file_test ("/usr/share/zoneinfo/Europe/Berlin", G_FILE_TEST_EXISTS))
        return TRUE;
    g_test_skip ("no /usr/share/zoneinfo/Europe/Berlin (tzdata)");
    return FALSE;
}

static void
test_difference (void)
{
    if (!have_berlin ())
        return;
    /* Across the spring change (a 23-hour day)... */
    check ("2026-03-30 - 2026-03-29", "1 day");
    check ("2026-03-29 - 2026-03-30", "-1 day");
    check ("2026-04-01 - 2026-03-01", "31 days");
    check ("2026-03-01 - 2026-04-01", "-31 days");
    /* ...the autumn one (a 25-hour day)... */
    check ("2026-10-26 - 2026-10-25", "1 day");
    check ("2026-11-01 - 2026-10-01", "31 days");
    /* ...and a whole year, across both. */
    check ("2027-01-01 - 2026-01-01", "365 days");
}

static int
between (int y1, int m1, int d1, int h1, int y2, int m2, int d2, int h2)
{
    GDateTime *a = g_date_time_new_local (y1, m1, d1, h1, 0, 0);
    GDateTime *b = g_date_time_new_local (y2, m2, d2, h2, 0, 0);
    int days = calendar_days_between (a, b);
    g_date_time_unref (a);
    g_date_time_unref (b);
    return days;
}

static void
test_calendar_days (void)
{
    if (!have_berlin ())
        return;
    /* The 23-hour day and the 25-hour day are one day each. */
    g_assert_cmpint (between (2026, 3, 29, 0, 2026, 3, 30, 0), ==, 1);
    g_assert_cmpint (between (2026, 10, 25, 0, 2026, 10, 26, 0), ==, 1);
    g_assert_cmpint (between (2026, 3, 30, 0, 2026, 3, 29, 0), ==, -1);
    /* By date, whatever the time of day: late evening to just after
     * midnight is a day, morning to evening of the same day none. */
    g_assert_cmpint (between (2026, 3, 28, 23, 2026, 3, 29, 1), ==, 1);
    g_assert_cmpint (between (2026, 3, 29, 1, 2026, 3, 29, 23), ==, 0);
    g_assert_cmpint (between (2026, 1, 1, 12, 2027, 1, 1, 12), ==, 365);
    g_assert_cmpint (between (2024, 1, 1, 0, 2025, 1, 1, 0), ==, 366);
}

/* Calendar days from a to b, counted by GDate. */
static int
julian_days (GDateTime *a, GDateTime *b)
{
    int y, m, d;
    g_date_time_get_ymd (a, &y, &m, &d);
    GDate *da = g_date_new_dmy (d, m, y);
    g_date_time_get_ymd (b, &y, &m, &d);
    GDate *db = g_date_new_dmy (d, m, y);
    int days = (int) g_date_get_julian (db) - (int) g_date_get_julian (da);
    g_date_free (da);
    g_date_free (db);
    return days;
}

static void
test_counting (void)
{
    if (!have_berlin ())
        return;
    /* Count towards a day in the other half of the year, so that the
     * span gains an hour (winter → summer) whatever today is: "until" a
     * summer day in winter, "since" a winter day in summer. */
    GDateTime *now = g_date_time_new_now_local ();
    GDateTime *today = g_date_time_new_local (g_date_time_get_year (now), g_date_time_get_month (now),
                                              g_date_time_get_day_of_month (now), 0, 0, 0);
    gboolean summer = g_date_time_is_daylight_savings (today);
    int year = g_date_time_get_year (today);
    GDateTime *target = summer ? g_date_time_new_local (year, 1, 15, 0, 0, 0)
                               : g_date_time_new_local (year + 1, 7, 15, 0, 0, 0);
    int days = summer ? julian_days (target, today) : julian_days (today, target);
    gchar *date = g_date_time_format (target, "%Y-%m-%d");
    gchar *query = g_strdup_printf ("days %s %s", summer ? "since" : "until", date);
    gchar *title = g_strdup_printf ("%d days", days);
    check (query, title);
    g_free (title);
    g_free (query);
    g_free (date);
    g_date_time_unref (target);
    g_date_time_unref (today);
    g_date_time_unref (now);
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/dates-dst/calendar-days", test_calendar_days);
    g_test_add_func ("/dates-dst/difference", test_difference);
    g_test_add_func ("/dates-dst/counting", test_counting);
    return g_test_run ();
}
