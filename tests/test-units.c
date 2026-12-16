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

/* Unit conversions: units_convert () and units_format (). */
#include "koi-launcher.h"

static void
check (const gchar *query, const gchar *expected)
{
    double v;
    gchar *text = NULL;
    gboolean ok = units_convert (query, &v, &text);
    if (expected == NULL) {
        if (ok)
            g_error ("“%s”: expected no answer, got %s", query, text);
        g_assert_null (text);
        return;
    }
    if (!ok)
        g_error ("“%s”: expected %s, got no answer", query, expected);
    g_assert_cmpstr (text, ==, expected);
    g_free (text);
}

static void
test_kinds (void)
{
    check ("5 km in mi", "3.10686 mi");
    check ("1 lb in kg", "0.453592 kg");
    check ("3 cups to ml", "709.765 ml");
    check ("1 ha in sqm", "10000 m²");
    check ("1 sq ft in sq in", "144 in²");
    check ("1 m³ in l", "1000 l");
    check ("90 min in h", "1.5 h");
    check ("60 mph in km/h", "96.5606 km/h");
    check ("2 GiB in MB", "2147.48 MB");
    check ("1 kwh in kj", "3600 kJ");
    check ("1 hp in w", "745.7 W");
    check ("1 atm in kpa", "101.325 kPa");
    check ("180 deg in rad", "3.14159 rad");
    check ("2.4 ghz in mhz", "2400 MHz");
}

static void
test_temperature (void)
{
    check ("100 f to c", "37.7778 °C");
    check ("100 c to f", "212 °F");
    check ("0 k to c", "-273.15 °C");
    check ("-40 c to f", "-40 °F");
    check ("0 c in k", "273.15 K");
}

static void
test_spelling (void)
{
    /* The exact spelling first: B is a byte, b a bit. */
    check ("1 b to B", "0.125 B");
    check ("1 B to bit", "8 bit");
    /* Then lower case, names, plurals and extra spaces. */
    check ("1 KM IN M", "1000 m");
    check ("2 kilometres in metres", "2000 m");
    check ("1  nautical   mile in km", "1.852 km");
    check ("5 in in cm", "12.7 cm");
    check ("5 ' in cm", "152.4 cm");
    /* Every connecting word. */
    check ("1 m to cm", "100 cm");
    check ("1 m as cm", "100 cm");
    check ("1 m into cm", "100 cm");
    check ("1 m = cm", "100 cm");
    check ("1 m -> cm", "100 cm");
}

static void
test_amounts (void)
{
    check ("(1+1) km to m", "2000 m");
    check ("2*3 ft in in", "72 in");
    check ("1,5 l in ml", "1500 ml");
}

static void
test_refused (void)
{
    /* Different kinds, unknown units, no number, no target. */
    check ("5 kg in m", NULL);
    check ("5 foo in m", NULL);
    check ("km in mi", NULL);
    check ("5 km", NULL);
    check ("5 km in", NULL);
    check ("hello", NULL);
}

static void
test_format (void)
{
    const struct {
        double v;
        const gchar *text;
    } cases[] = {
        { 0, "0" }, { 3.106855961, "3.10686" }, { 1234567, "1234567" }, { 0.000123456, "0.000123456" },
        { -273.15, "-273.15" }, { 1e-7, "1e-07" }, { 1e15, "1e+15" }, { 2.5, "2.5" }, { 100, "100" },
    };
    for (guint i = 0; i < G_N_ELEMENTS (cases); i++) {
        gchar *s = units_format (cases[i].v);
        g_assert_cmpstr (s, ==, cases[i].text);
        g_free (s);
    }
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/units/kinds", test_kinds);
    g_test_add_func ("/units/temperature", test_temperature);
    g_test_add_func ("/units/spelling", test_spelling);
    g_test_add_func ("/units/amounts", test_amounts);
    g_test_add_func ("/units/refused", test_refused);
    g_test_add_func ("/units/format", test_format);
    return g_test_run ();
}
