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

/* "5 km in mi", "100 f to c", "2 GiB as MB", "3 cups in ml": a number (or
 * arithmetic), a unit, in/to/as, a unit of the same kind. Each unit is a
 * factor to its kind's base unit; temperatures also have an offset. */
#include <math.h>
#include <string.h>
#include "koi-launcher.h"

typedef struct {
    const gchar *kind;
    double factor;
    const gchar *symbol;
    const gchar *names[8];   /* NULL-terminated */
    double offset;
} Unit;

static const Unit units[] = {
    { "length", 1e-9, "nm", { "nanometer", "nanometers", "nanometre", "nanometres", NULL }, 0 },
    { "length", 1e-6, "µm", { "um", "micrometer", "micrometers", "micron", "microns", NULL }, 0 },
    { "length", 1e-3, "mm", { "millimeter", "millimeters", "millimetre", "millimetres", NULL }, 0 },
    { "length", 1e-2, "cm", { "centimeter", "centimeters", "centimetre", "centimetres", NULL }, 0 },
    { "length", 1, "m", { "meter", "meters", "metre", "metres", NULL }, 0 },
    { "length", 1e3, "km", { "kilometer", "kilometers", "kilometre", "kilometres", NULL }, 0 },
    { "length", 0.0254, "in", { "inch", "inches", "\"", NULL }, 0 },
    { "length", 0.3048, "ft", { "foot", "feet", "'", NULL }, 0 },
    { "length", 0.9144, "yd", { "yard", "yards", NULL }, 0 },
    { "length", 1609.344, "mi", { "mile", "miles", NULL }, 0 },
    { "length", 1852, "nmi", { "nautical mile", "nautical miles", NULL }, 0 },
    { "length", 9.4607e15, "ly", { "light year", "light years", "lightyear", "lightyears", NULL }, 0 },

    { "mass", 1e-6, "mg", { "milligram", "milligrams", NULL }, 0 },
    { "mass", 1e-3, "g", { "gram", "grams", NULL }, 0 },
    { "mass", 1, "kg", { "kilogram", "kilograms", "kilo", "kilos", NULL }, 0 },
    { "mass", 1000, "t", { "tonne", "tonnes", "metric ton", "metric tons", NULL }, 0 },
    { "mass", 0.45359237, "lb", { "lbs", "pound", "pounds", NULL }, 0 },
    { "mass", 0.028349523125, "oz", { "ounce", "ounces", NULL }, 0 },
    { "mass", 6.35029318, "st", { "stone", "stones", NULL }, 0 },

    { "volume", 1e-3, "ml", { "milliliter", "milliliters", "millilitre", "millilitres", NULL }, 0 },
    { "volume", 1e-2, "cl", { "centiliter", "centiliters", "centilitre", "centilitres", NULL }, 0 },
    { "volume", 1e-1, "dl", { "deciliter", "deciliters", "decilitre", "decilitres", NULL }, 0 },
    { "volume", 1, "l", { "liter", "liters", "litre", "litres", NULL }, 0 },
    { "volume", 1000, "m³", { "m3", "cubic meter", "cubic meters", "cubic metre", "cubic metres", NULL }, 0 },
    { "volume", 3.785411784, "gal", { "gallon", "gallons", NULL }, 0 },
    { "volume", 0.946352946, "qt", { "quart", "quarts", NULL }, 0 },
    { "volume", 0.473176473, "pt", { "pint", "pints", NULL }, 0 },
    { "volume", 0.2365882365, "cup", { "cups", NULL }, 0 },
    { "volume", 0.0295735295625, "fl oz", { "floz", "fluid ounce", "fluid ounces", NULL }, 0 },
    { "volume", 0.01478676478125, "tbsp", { "tablespoon", "tablespoons", NULL }, 0 },
    { "volume", 0.00492892159375, "tsp", { "teaspoon", "teaspoons", NULL }, 0 },

    { "area", 1e-4, "cm²", { "cm2", "square centimeter", "square centimeters", NULL }, 0 },
    { "area", 1, "m²", { "m2", "sqm", "square meter", "square meters", "square metre", "square metres", NULL }, 0 },
    { "area", 1e4, "ha", { "hectare", "hectares", NULL }, 0 },
    { "area", 1e6, "km²", { "km2", "square kilometer", "square kilometers", NULL }, 0 },
    { "area", 0.00064516, "in²", { "in2", "sq in", "square inch", "square inches", NULL }, 0 },
    { "area", 0.09290304, "ft²", { "ft2", "sq ft", "sqft", "square foot", "square feet", NULL }, 0 },
    { "area", 4046.8564224, "acre", { "acres", "ac", NULL }, 0 },
    { "area", 2589988.110336, "mi²", { "mi2", "sq mi", "square mile", "square miles", NULL }, 0 },

    { "time", 1e-3, "ms", { "millisecond", "milliseconds", NULL }, 0 },
    { "time", 1, "s", { "sec", "secs", "second", "seconds", NULL }, 0 },
    { "time", 60, "min", { "mins", "minute", "minutes", NULL }, 0 },
    { "time", 3600, "h", { "hr", "hrs", "hour", "hours", NULL }, 0 },
    { "time", 86400, "d", { "day", "days", NULL }, 0 },
    { "time", 604800, "wk", { "week", "weeks", NULL }, 0 },
    { "time", 2629746, "month", { "months", NULL }, 0 },
    { "time", 31556952, "yr", { "year", "years", NULL }, 0 },

    { "speed", 1, "m/s", { "mps", "meters per second", NULL }, 0 },
    { "speed", 1 / 3.6, "km/h", { "kmh", "kph", "kilometers per hour", NULL }, 0 },
    { "speed", 0.44704, "mph", { "miles per hour", NULL }, 0 },
    { "speed", 0.514444, "kn", { "knot", "knots", NULL }, 0 },
    { "speed", 0.3048, "ft/s", { "fps", NULL }, 0 },

    { "data", 0.125, "bit", { "bits", "b", NULL }, 0 },
    { "data", 1, "B", { "byte", "bytes", NULL }, 0 },
    { "data", 1e3, "kB", { "kb", "KB", "kilobyte", "kilobytes", NULL }, 0 },
    { "data", 1e6, "MB", { "mb", "megabyte", "megabytes", NULL }, 0 },
    { "data", 1e9, "GB", { "gb", "gigabyte", "gigabytes", NULL }, 0 },
    { "data", 1e12, "TB", { "tb", "terabyte", "terabytes", NULL }, 0 },
    { "data", 1024, "KiB", { "kib", "kibibyte", "kibibytes", NULL }, 0 },
    { "data", 1048576, "MiB", { "mib", "mebibyte", "mebibytes", NULL }, 0 },
    { "data", 1073741824, "GiB", { "gib", "gibibyte", "gibibytes", NULL }, 0 },
    { "data", 1099511627776, "TiB", { "tib", "tebibyte", "tebibytes", NULL }, 0 },
    { "data", 125, "kbit", { "kbps", "kilobit", "kilobits", NULL }, 0 },
    { "data", 125000, "Mbit", { "mbit", "mbps", "megabit", "megabits", NULL }, 0 },
    { "data", 125000000, "Gbit", { "gbit", "gbps", "gigabit", "gigabits", NULL }, 0 },

    { "temperature", 1, "°C", { "c", "°c", "celsius", "centigrade", NULL }, 273.15 },
    { "temperature", 5.0 / 9.0, "°F", { "f", "°f", "fahrenheit", NULL }, 459.67 * 5.0 / 9.0 },
    { "temperature", 1, "K", { "k", "kelvin", "kelvins", NULL }, 0 },

    { "energy", 1, "J", { "j", "joule", "joules", NULL }, 0 },
    { "energy", 1e3, "kJ", { "kj", "kilojoule", "kilojoules", NULL }, 0 },
    { "energy", 4.184, "cal", { "calorie", "calories", NULL }, 0 },
    { "energy", 4184, "kcal", { "kilocalorie", "kilocalories", NULL }, 0 },
    { "energy", 3600, "Wh", { "wh", "watt hour", "watt hours", NULL }, 0 },
    { "energy", 3.6e6, "kWh", { "kwh", "kilowatt hour", "kilowatt hours", NULL }, 0 },
    { "energy", 1055.05585, "BTU", { "btu", NULL }, 0 },

    { "power", 1, "W", { "w", "watt", "watts", NULL }, 0 },
    { "power", 1e3, "kW", { "kw", "kilowatt", "kilowatts", NULL }, 0 },
    { "power", 1e6, "MW", { "megawatt", "megawatts", NULL }, 0 },
    { "power", 745.69987, "hp", { "horsepower", NULL }, 0 },

    { "pressure", 1, "Pa", { "pa", "pascal", "pascals", NULL }, 0 },
    { "pressure", 1e3, "kPa", { "kpa", NULL }, 0 },
    { "pressure", 1e5, "bar", { "bars", NULL }, 0 },
    { "pressure", 100, "mbar", { "millibar", "hpa", "hPa", NULL }, 0 },
    { "pressure", 6894.757293, "psi", { "PSI", NULL }, 0 },
    { "pressure", 101325, "atm", { "atmosphere", "atmospheres", NULL }, 0 },
    { "pressure", 133.322387, "mmHg", { "mmhg", NULL }, 0 },

    { "angle", 1, "rad", { "radian", "radians", NULL }, 0 },
    { "angle", G_PI / 180, "°", { "deg", "degree", "degrees", NULL }, 0 },
    { "angle", 2 * G_PI, "turn", { "turns", "rev", "revolution", "revolutions", NULL }, 0 },

    { "frequency", 1, "Hz", { "hz", "hertz", NULL }, 0 },
    { "frequency", 1e3, "kHz", { "khz", NULL }, 0 },
    { "frequency", 1e6, "MHz", { "mhz", NULL }, 0 },
    { "frequency", 1e9, "GHz", { "ghz", NULL }, 0 },


};

/* symbol or name → Unit; later definitions win, as they're added in order. */
static GHashTable *table;

static void
build (void)
{
    if (table != NULL)
        return;
    table = g_hash_table_new (g_str_hash, g_str_equal);
    for (guint i = 0; i < G_N_ELEMENTS (units); i++) {
        const Unit *u = &units[i];
        g_hash_table_insert (table, (gpointer) u->symbol, (gpointer) u);
        for (int j = 0; u->names[j] != NULL; j++)
            g_hash_table_insert (table, (gpointer) u->names[j], (gpointer) u);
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

/* Exact spelling first ("B" byte, "b" bit), then lower case. */
static const Unit *
find (const gchar *name)
{
    gchar *n = g_strstrip (g_strdup (name));
    while (strstr (n, "  ") != NULL) {
        gchar *shorter = replace (n, "  ", " ");
        g_free (n);
        n = shorter;
    }
    const Unit *u = g_hash_table_lookup (table, n);
    if (u == NULL) {
        gchar *down = g_utf8_strdown (n, -1);
        u = g_hash_table_lookup (table, down);
        g_free (down);
    }
    g_free (n);
    return u;
}

static GRegex *pattern;

/* "5 km in mi" → value 3.10686, text "3.10686 mi". text is NULL when
 * FALSE is returned. */
gboolean
units_convert (const gchar *query, double *value, gchar **text)
{
    *value = 0;
    *text = NULL;
    build ();
    if (pattern == NULL) {
        pattern = g_regex_new (
            "^(.*?[0-9.)])\\s*([^0-9\\s()][^0-9()]*?)\\s+(?:in|to|as|into|=|->)\\s+([^0-9()]+?)\\s*$",
            G_REGEX_CASELESS, 0, NULL);
        if (pattern == NULL)
            return FALSE;
    }
    GMatchInfo *m;
    if (!g_regex_match (pattern, query, 0, &m)) {
        g_match_info_free (m);
        return FALSE;
    }
    gchar *from_name = g_match_info_fetch (m, 2);
    gchar *to_name = g_match_info_fetch (m, 3);
    gchar *amount_text = g_match_info_fetch (m, 1);
    g_match_info_free (m);
    const Unit *from = find (from_name);
    const Unit *to = find (to_name);
    double amount;
    gboolean ok = from != NULL && to != NULL && strcmp (from->kind, to->kind) == 0
        && calc_evaluate (amount_text, &amount, FALSE);
    g_free (from_name);
    g_free (to_name);
    g_free (amount_text);
    if (!ok)
        return FALSE;
    double base_value = amount * from->factor + from->offset;
    *value = (base_value - to->offset) / to->factor;
    gchar *number = units_format (*value);
    *text = g_strdup_printf ("%s %s", number, to->symbol);
    g_free (number);
    return TRUE;
}

/* Six significant digits, no trailing zeros, no exponent unless huge. */
gchar *
units_format (double v)
{
    if (v == 0)
        return g_strdup ("0");
    double magnitude = fabs (v);
    gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];
    if (magnitude >= 1e15 || magnitude < 1e-6)
        return g_strdup (g_ascii_formatd (buffer, sizeof buffer, "%.6g", v));
    int decimals = MAX (0, 5 - (int) floor (log10 (magnitude)));
    gchar *format = g_strdup_printf ("%%.%df", decimals);
    gchar *s = g_strdup (g_ascii_formatd (buffer, sizeof buffer, format, v));
    g_free (format);
    if (strchr (s, '.') != NULL) {
        gsize length = strlen (s);
        while (length > 0 && s[length - 1] == '0')
            s[--length] = '\0';
        if (length > 0 && s[length - 1] == '.')
            s[--length] = '\0';
    }
    return s;
}
