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

/* Arithmetic ("2^10 / 4", "sqrt(2) * pi"; needs an operator or function,
 * so plain numbers don't trigger it), unit conversions (units.c) and
 * date maths (dates.c). */
#include <errno.h>
#include <math.h>
#include <string.h>
#include "koi-launcher.h"

typedef struct {
    Provider parent;
} CalculatorProvider;

/* Copies text when run. */
static gboolean
copy_func (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

static Action *
copy_action (const gchar *title, const gchar *text)
{
    return action_new (title, copy_func, g_strdup (text), g_free);
}

static Item *
answer_item (const gchar *title, const gchar *subtitle, const gchar *icon)
{
    Item *item = item_new ("calculator", title);
    item_set (&item->subtitle, subtitle);
    gchar *symbolic = g_strconcat (icon, "-symbolic", NULL);
    const gchar *names[] = { icon, symbolic, "accessories-calculator" };
    GIcon *gicon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, gicon);
    g_object_unref (gicon);
    g_free (symbolic);
    item_set (&item->accessory, "Calculator");
    item_set (&item->section, "Calculator");
    item->group = GROUP_TOP;
    item->remember = FALSE;
    item->customizable = FALSE;
    item_set (&item->style, "calculator");
    return item;
}

static void
calculator_search (Provider *p, const gchar *query, GPtrArray *results)
{
    double value;
    gchar *text;
    if (units_convert (query, &value, &text)) {
        gchar *number = units_format (value);
        Item *item = answer_item (text, query, "accessories-calculator");
        item_add (item, copy_action ("Copy Answer", text));
        item_add (item, copy_action ("Copy Number", number));
        g_ptr_array_add (results, item);
        g_free (number);
        g_free (text);
        return;
    }
    DateAnswer *date = dates_evaluate (query);
    if (date != NULL) {
        Item *item = answer_item (date->title, date->subtitle, "x-office-calendar");
        item_add (item, copy_action ("Copy Answer", date->title));
        if (g_strcmp0 (date->iso, "") != 0)
            item_add (item, copy_action ("Copy ISO Date", date->iso));
        g_ptr_array_add (results, item);
        date_answer_free (date);
        return;
    }
    if (!calc_evaluate (query, &value, TRUE))
        return;
    gchar *answer = calc_format (value);
    Item *item = answer_item (answer, query, "accessories-calculator");
    item_add (item, copy_action ("Copy Answer", answer));
    gchar *expression = g_strdup_printf ("%s = %s", query, answer);
    item_add (item, copy_action ("Copy Expression", expression));
    g_free (expression);
    g_ptr_array_add (results, item);
    g_free (answer);
}

static const ProviderClass calculator_class = {
    .search = calculator_search,
};

Provider *
calculator_provider_new (void)
{
    CalculatorProvider *self = g_new0 (CalculatorProvider, 1);
    self->parent.klass = &calculator_class;
    return &self->parent;
}

/* ---- Calc ---- */

/* Recursive descent over ASCII:
 *   expr   = term   (("+" | "-") term)*
 *   term   = unary  (("*" | "/" | "%") unary)*
 *   unary  = ("-" | "+") unary | power
 *   power  = atom ("^" unary)?          right-associative
 *   atom   = number | "(" expr ")" | name | name "(" expr ")"
 * A syntax error sets failed; every step returns at once after it. */
typedef struct {
    const gchar *s;
    int length;
    int pos;
    /* Saw an operator or function: worth showing as a result. */
    gboolean operated;
    gboolean failed;
} Parser;

#define FAIL(p) do { (p)->failed = TRUE; return 0; } while (0)
#define CHECK(p) do { if ((p)->failed) return 0; } while (0)

static double expr (Parser *p);
static double unary (Parser *p);

static void
skip (Parser *p)
{
    while (p->pos < p->length && p->s[p->pos] == ' ')
        p->pos++;
}

static gboolean
eat (Parser *p, char c)
{
    skip (p);
    if (p->pos < p->length && p->s[p->pos] == c) {
        p->pos++;
        return TRUE;
    }
    return FALSE;
}

/* g_ascii_strtod over the whole text, as Vala's double.try_parse (). */
static gboolean
try_parse_double (const gchar *text, double *v)
{
    gchar *end;
    errno = 0;
    *v = g_ascii_strtod (text, &end);
    return *end == '\0' && errno != ERANGE;
}

static double
atom (Parser *p)
{
    skip (p);
    if (eat (p, '(')) {
        double v = expr (p);
        CHECK (p);
        if (!eat (p, ')'))
            FAIL (p);   /* missing ) */
        return v;
    }
    int start = p->pos;
    if (p->pos < p->length && (g_ascii_isdigit (p->s[p->pos]) || p->s[p->pos] == '.')) {
        while (p->pos < p->length && (g_ascii_isdigit (p->s[p->pos]) || p->s[p->pos] == '.'))
            p->pos++;
        gchar *number = g_strndup (p->s + start, p->pos - start);
        double v;
        gboolean ok = try_parse_double (number, &v);
        g_free (number);
        if (!ok)
            FAIL (p);   /* bad number */
        return v;
    }
    while (p->pos < p->length && g_ascii_isalpha (p->s[p->pos]))
        p->pos++;
    gchar *name = g_utf8_strdown (p->s + start, p->pos - start);
    double constant = 0;
    gboolean is_constant = TRUE;
    if (strcmp (name, "pi") == 0)
        constant = G_PI;
    else if (strcmp (name, "tau") == 0)
        constant = 2 * G_PI;
    else if (strcmp (name, "e") == 0)
        constant = G_E;
    else
        is_constant = FALSE;
    if (is_constant || name[0] == '\0') {
        gboolean empty = name[0] == '\0';
        g_free (name);
        if (empty)
            FAIL (p);   /* expected a value */
        return constant;
    }
    if (!eat (p, '(')) {
        g_free (name);
        FAIL (p);   /* unknown name */
    }
    double x = expr (p);
    if (p->failed || !eat (p, ')')) {
        g_free (name);
        FAIL (p);   /* missing ) */
    }
    p->operated = TRUE;
    static const struct {
        const gchar *name;
        double (*func) (double);
    } functions[] = {
        { "sqrt", sqrt }, { "cbrt", cbrt }, { "abs", fabs },
        { "sin", sin }, { "cos", cos }, { "tan", tan },
        { "asin", asin }, { "acos", acos }, { "atan", atan },
        { "ln", log }, { "log", log10 }, { "exp", exp },
        { "floor", floor }, { "ceil", ceil }, { "round", round },
    };
    for (guint i = 0; i < G_N_ELEMENTS (functions); i++) {
        if (strcmp (name, functions[i].name) == 0) {
            g_free (name);
            return functions[i].func (x);
        }
    }
    g_free (name);
    FAIL (p);   /* unknown function */
}

static double
power (Parser *p)
{
    double base_value = atom (p);
    CHECK (p);
    if (eat (p, '^')) {
        p->operated = TRUE;
        double exponent = unary (p);
        CHECK (p);
        return pow (base_value, exponent);
    }
    return base_value;
}

static double
unary (Parser *p)
{
    if (eat (p, '-')) {
        double v = unary (p);
        CHECK (p);
        return -v;
    }
    if (eat (p, '+'))
        return unary (p);
    return power (p);
}

static double
term (Parser *p)
{
    double v = unary (p);
    CHECK (p);
    while (TRUE) {
        if (eat (p, '*'))
            v *= unary (p);
        else if (eat (p, '/'))
            v /= unary (p);
        else if (eat (p, '%'))
            v = fmod (v, unary (p));
        else
            return v;
        CHECK (p);
        p->operated = TRUE;
    }
}

static double
expr (Parser *p)
{
    double v = term (p);
    CHECK (p);
    while (TRUE) {
        if (eat (p, '+'))
            v += term (p);
        else if (eat (p, '-'))
            v -= term (p);
        else
            return v;
        CHECK (p);
        p->operated = TRUE;
    }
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

/* need_operator: plain numbers ("42") don't count as a calculation. */
gboolean
calc_evaluate (const gchar *text, double *value, gboolean need_operator)
{
    *value = 0;
    /* "×" and "÷" from copied text; "," as a decimal comma. */
    gchar *a = replace (text, "×", "*");
    gchar *b = replace (a, "÷", "/");
    gchar *source = replace (b, ",", ".");
    g_free (a);
    g_free (b);
    g_strstrip (source);
    if (*source == '\0') {
        g_free (source);
        return FALSE;
    }
    Parser parser = { .s = source, .length = strlen (source) };
    double v = expr (&parser);
    if (!parser.failed) {
        skip (&parser);
        if (parser.pos < parser.length)
            parser.failed = TRUE;   /* trailing input */
    }
    g_free (source);
    if (parser.failed)
        return FALSE;
    *value = v;
    return (parser.operated || !need_operator) && isfinite (v);
}

/* Below 2^53 a double holds every whole number exactly; from there on
 * neighbouring integers share a double (2^53 + 1 == 2^53). */
#define EXACT_INTEGER_LIMIT 9007199254740992.0

/* Whole numbers in full while they are exact, else 12 significant digits. */
gchar *
calc_format (double v)
{
    if (v == floor (v) && fabs (v) < EXACT_INTEGER_LIMIT)
        return g_strdup_printf ("%.0f", v == 0 ? 0 : v);
    gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];
    return g_strdup (g_ascii_formatd (buffer, sizeof buffer, "%.12g", v));
}
