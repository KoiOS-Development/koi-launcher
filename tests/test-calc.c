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

/* The calculator's expressions: calc_evaluate () and calc_format (). */
#include "koi-launcher.h"

/* The answer to text as calc_format () shows it, or NULL for none. */
static gchar *
answer (const gchar *text, gboolean need_operator)
{
    double v;
    if (!calc_evaluate (text, &v, need_operator))
        return NULL;
    return calc_format (v);
}

static void
check (const gchar *text, const gchar *expected)
{
    gchar *got = answer (text, TRUE);
    if (g_strcmp0 (got, expected) != 0)
        g_error ("“%s”: expected %s, got %s", text, expected != NULL ? expected : "no answer",
                 got != NULL ? got : "no answer");
    g_free (got);
}

static void
test_arithmetic (void)
{
    check ("1 + 2", "3");
    check ("7 - 10", "-3");
    check ("6 * 7", "42");
    check ("1 / 4", "0.25");
    check ("17 % 5", "2");
    check ("2^10", "1024");
    check ("2^10/4 + sqrt(16)", "260");
    check ("0.1 + 0.2", "0.3");
    check ("10 / 3", "3.33333333333");
    check (".5 + .5", "1");
    check ("10^15 + 1", "1000000000000001");
    check ("2^53 - 1", "9007199254740991");
}

static void
test_precedence (void)
{
    check ("1 + 2 * 3", "7");
    check ("(1 + 2) * 3", "9");
    check ("2 * 3 ^ 2", "18");
    /* ^ is right-associative and binds tighter than a leading minus. */
    check ("2^3^2", "512");
    check ("-2^2", "-4");
    check ("2 * -3", "-6");
    check ("--3 + 1", "4");
    check ("10 - 2 - 3", "5");
    check ("64 / 4 / 2", "8");
}

static void
test_functions (void)
{
    check ("sqrt(2) * sqrt(2)", "2");
    check ("cbrt(27)", "3");
    check ("abs(-2)", "2");
    check ("sin(pi/2)", "1");
    check ("cos(0)", "1");
    check ("tan(0)", "0");
    check ("ln(e)", "1");
    check ("log(1000)", "3");
    check ("exp(0)", "1");
    check ("floor(2.7) + ceil(2.2) + round(2.5)", "8");
    check ("SQRT(16)", "4");
    check ("tau / pi", "2");
}

static void
test_input_forms (void)
{
    /* From copied text: × and ÷; and the decimal comma. */
    check ("3×4", "12");
    check ("8÷2", "4");
    check ("1,5 * 2", "3");
    check ("  2 +   2  ", "4");
}

static void
test_need_operator (void)
{
    double v;
    /* Plain numbers and constants aren't calculations... */
    g_assert_false (calc_evaluate ("42", &v, TRUE));
    g_assert_false (calc_evaluate ("pi", &v, TRUE));
    g_assert_false (calc_evaluate ("-3", &v, TRUE));
    /* ...unless asked for (units: "5 km in mi"). */
    g_assert_true (calc_evaluate ("42", &v, FALSE));
    g_assert_cmpfloat (v, ==, 42);
    g_assert_true (calc_evaluate ("(1+1)", &v, FALSE));
    g_assert_cmpfloat (v, ==, 2);
}

static void
test_errors (void)
{
    const gchar *bad[] = {
        "", "   ", "2 +", "(1 + 2", "1 + 2)", "foo(1)", "sqrt 4", "1.2.3 + 1", "abc", "2 3",
        "1 / 0", "sqrt(-1) + 1", "2(3)", "1 + * 2",
    };
    for (guint i = 0; i < G_N_ELEMENTS (bad); i++) {
        double v;
        if (calc_evaluate (bad[i], &v, TRUE))
            g_error ("“%s” gave an answer", bad[i]);
    }
}

static void
test_format (void)
{
    const struct {
        double v;
        const gchar *text;
    } cases[] = {
        { 0, "0" }, { -0.0, "0" }, { 260, "260" }, { -42, "-42" }, { 2.5, "2.5" },
        { 1.0 / 3, "0.333333333333" }, { 123456789012345, "123456789012345" }, { 1e-7, "1e-07" },
        /* Whole numbers in full while a double holds them exactly (below 2^53)... */
        { 1e15, "1000000000000000" }, { 1e15 + 1, "1000000000000001" },
        { 9007199254740991.0, "9007199254740991" }, { -9007199254740991.0, "-9007199254740991" },
        /* ...and from 2^53 on an exponent: 2^53 + 1 is the same double. */
        { 9007199254740992.0, "9.00719925474e+15" }, { 1e16, "1e+16" }, { -1e20, "-1e+20" },
    };
    for (guint i = 0; i < G_N_ELEMENTS (cases); i++) {
        gchar *s = calc_format (cases[i].v);
        g_assert_cmpstr (s, ==, cases[i].text);
        g_free (s);
    }
}

int
main (int argc, char **argv)
{
    g_test_init (&argc, &argv, NULL);
    g_test_add_func ("/calc/arithmetic", test_arithmetic);
    g_test_add_func ("/calc/precedence", test_precedence);
    g_test_add_func ("/calc/functions", test_functions);
    g_test_add_func ("/calc/input-forms", test_input_forms);
    g_test_add_func ("/calc/need-operator", test_need_operator);
    g_test_add_func ("/calc/errors", test_errors);
    g_test_add_func ("/calc/format", test_format);
    return g_test_run ();
}
