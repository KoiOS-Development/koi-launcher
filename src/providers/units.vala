/* "5 km in mi", "100 f to c", "2 GiB as MB", "3 cups in ml": a number (or
 * arithmetic), a unit, in/to/as, a unit of the same kind. Each unit is a
 * factor to its kind's base unit; temperatures also have an offset. */
namespace KoiLauncher.Units {

private class Unit {
    public string symbol;
    public string kind;
    public double factor;
    public double offset;
}

private HashTable<string, Unit>? table;

private void define (string kind, double factor, string symbol, string[] names, double offset = 0) {
    var u = new Unit ();
    u.symbol = symbol;
    u.kind = kind;
    u.factor = factor;
    u.offset = offset;
    table[symbol] = u;
    foreach (var n in names)
        table[n] = u;
}

private void build () {
    if (table != null)
        return;
    table = new HashTable<string, Unit> (str_hash, str_equal);

    define ("length", 1e-9, "nm", { "nanometer", "nanometers", "nanometre", "nanometres" });
    define ("length", 1e-6, "µm", { "um", "micrometer", "micrometers", "micron", "microns" });
    define ("length", 1e-3, "mm", { "millimeter", "millimeters", "millimetre", "millimetres" });
    define ("length", 1e-2, "cm", { "centimeter", "centimeters", "centimetre", "centimetres" });
    define ("length", 1, "m", { "meter", "meters", "metre", "metres" });
    define ("length", 1e3, "km", { "kilometer", "kilometers", "kilometre", "kilometres" });
    define ("length", 0.0254, "in", { "inch", "inches", "\"" });
    define ("length", 0.3048, "ft", { "foot", "feet", "'" });
    define ("length", 0.9144, "yd", { "yard", "yards" });
    define ("length", 1609.344, "mi", { "mile", "miles" });
    define ("length", 1852, "nmi", { "nautical mile", "nautical miles" });
    define ("length", 9.4607e15, "ly", { "light year", "light years", "lightyear", "lightyears" });

    define ("mass", 1e-6, "mg", { "milligram", "milligrams" });
    define ("mass", 1e-3, "g", { "gram", "grams" });
    define ("mass", 1, "kg", { "kilogram", "kilograms", "kilo", "kilos" });
    define ("mass", 1000, "t", { "tonne", "tonnes", "metric ton", "metric tons" });
    define ("mass", 0.45359237, "lb", { "lbs", "pound", "pounds" });
    define ("mass", 0.028349523125, "oz", { "ounce", "ounces" });
    define ("mass", 6.35029318, "st", { "stone", "stones" });

    define ("volume", 1e-3, "ml", { "milliliter", "milliliters", "millilitre", "millilitres" });
    define ("volume", 1e-2, "cl", { "centiliter", "centiliters", "centilitre", "centilitres" });
    define ("volume", 1e-1, "dl", { "deciliter", "deciliters", "decilitre", "decilitres" });
    define ("volume", 1, "l", { "liter", "liters", "litre", "litres" });
    define ("volume", 1000, "m³", { "m3", "cubic meter", "cubic meters", "cubic metre", "cubic metres" });
    define ("volume", 3.785411784, "gal", { "gallon", "gallons" });
    define ("volume", 0.946352946, "qt", { "quart", "quarts" });
    define ("volume", 0.473176473, "pt", { "pint", "pints" });
    define ("volume", 0.2365882365, "cup", { "cups" });
    define ("volume", 0.0295735295625, "fl oz", { "floz", "fluid ounce", "fluid ounces" });
    define ("volume", 0.01478676478125, "tbsp", { "tablespoon", "tablespoons" });
    define ("volume", 0.00492892159375, "tsp", { "teaspoon", "teaspoons" });

    define ("area", 1e-4, "cm²", { "cm2", "square centimeter", "square centimeters" });
    define ("area", 1, "m²", { "m2", "sqm", "square meter", "square meters", "square metre", "square metres" });
    define ("area", 1e4, "ha", { "hectare", "hectares" });
    define ("area", 1e6, "km²", { "km2", "square kilometer", "square kilometers" });
    define ("area", 0.00064516, "in²", { "in2", "sq in", "square inch", "square inches" });
    define ("area", 0.09290304, "ft²", { "ft2", "sq ft", "sqft", "square foot", "square feet" });
    define ("area", 4046.8564224, "acre", { "acres", "ac" });
    define ("area", 2589988.110336, "mi²", { "mi2", "sq mi", "square mile", "square miles" });

    define ("time", 1e-3, "ms", { "millisecond", "milliseconds" });
    define ("time", 1, "s", { "sec", "secs", "second", "seconds" });
    define ("time", 60, "min", { "mins", "minute", "minutes" });
    define ("time", 3600, "h", { "hr", "hrs", "hour", "hours" });
    define ("time", 86400, "d", { "day", "days" });
    define ("time", 604800, "wk", { "week", "weeks" });
    define ("time", 2629746, "month", { "months" });
    define ("time", 31556952, "yr", { "year", "years" });

    define ("speed", 1, "m/s", { "mps", "meters per second" });
    define ("speed", 1 / 3.6, "km/h", { "kmh", "kph", "kilometers per hour" });
    define ("speed", 0.44704, "mph", { "miles per hour" });
    define ("speed", 0.514444, "kn", { "knot", "knots" });
    define ("speed", 0.3048, "ft/s", { "fps" });

    define ("data", 0.125, "bit", { "bits", "b" });
    define ("data", 1, "B", { "byte", "bytes" });
    define ("data", 1e3, "kB", { "kb", "KB", "kilobyte", "kilobytes" });
    define ("data", 1e6, "MB", { "mb", "megabyte", "megabytes" });
    define ("data", 1e9, "GB", { "gb", "gigabyte", "gigabytes" });
    define ("data", 1e12, "TB", { "tb", "terabyte", "terabytes" });
    define ("data", 1024, "KiB", { "kib", "kibibyte", "kibibytes" });
    define ("data", 1048576, "MiB", { "mib", "mebibyte", "mebibytes" });
    define ("data", 1073741824, "GiB", { "gib", "gibibyte", "gibibytes" });
    define ("data", 1099511627776, "TiB", { "tib", "tebibyte", "tebibytes" });
    define ("data", 125, "kbit", { "kbps", "kilobit", "kilobits" });
    define ("data", 125000, "Mbit", { "mbit", "mbps", "megabit", "megabits" });
    define ("data", 125000000, "Gbit", { "gbit", "gbps", "gigabit", "gigabits" });

    define ("temperature", 1, "°C", { "c", "°c", "celsius", "centigrade" }, 273.15);
    define ("temperature", 5.0 / 9.0, "°F", { "f", "°f", "fahrenheit" }, 459.67 * 5.0 / 9.0);
    define ("temperature", 1, "K", { "k", "kelvin", "kelvins" });

    define ("energy", 1, "J", { "j", "joule", "joules" });
    define ("energy", 1e3, "kJ", { "kj", "kilojoule", "kilojoules" });
    define ("energy", 4.184, "cal", { "calorie", "calories" });
    define ("energy", 4184, "kcal", { "kilocalorie", "kilocalories" });
    define ("energy", 3600, "Wh", { "wh", "watt hour", "watt hours" });
    define ("energy", 3.6e6, "kWh", { "kwh", "kilowatt hour", "kilowatt hours" });
    define ("energy", 1055.05585, "BTU", { "btu" });

    define ("power", 1, "W", { "w", "watt", "watts" });
    define ("power", 1e3, "kW", { "kw", "kilowatt", "kilowatts" });
    define ("power", 1e6, "MW", { "megawatt", "megawatts" });
    define ("power", 745.69987, "hp", { "horsepower" });

    define ("pressure", 1, "Pa", { "pa", "pascal", "pascals" });
    define ("pressure", 1e3, "kPa", { "kpa" });
    define ("pressure", 1e5, "bar", { "bars" });
    define ("pressure", 100, "mbar", { "millibar", "hpa", "hPa" });
    define ("pressure", 6894.757293, "psi", { "PSI" });
    define ("pressure", 101325, "atm", { "atmosphere", "atmospheres" });
    define ("pressure", 133.322387, "mmHg", { "mmhg" });

    define ("angle", 1, "rad", { "radian", "radians" });
    define ("angle", Math.PI / 180, "°", { "deg", "degree", "degrees" });
    define ("angle", 2 * Math.PI, "turn", { "turns", "rev", "revolution", "revolutions" });

    define ("frequency", 1, "Hz", { "hz", "hertz" });
    define ("frequency", 1e3, "kHz", { "khz" });
    define ("frequency", 1e6, "MHz", { "mhz" });
    define ("frequency", 1e9, "GHz", { "ghz" });
}

/* Exact spelling first ("B" byte, "b" bit), then lower case. */
private Unit? find (string name) {
    var n = name.strip ();
    while ("  " in n)
        n = n.replace ("  ", " ");
    return table[n] ?? table[n.down ()];
}

private Regex? pattern;

/* "5 km in mi" → value 3.10686, text "3.10686 mi". */
public bool convert (string query, out double value, out string text) {
    value = 0;
    text = "";
    build ();
    if (pattern == null) {
        try {
            pattern = new Regex (
                "^(.*?[0-9.)])\\s*([^0-9\\s()][^0-9()]*?)\\s+(?:in|to|as|into|=|->)\\s+([^0-9()]+?)\\s*$",
                RegexCompileFlags.CASELESS);
        } catch (RegexError e) {
            return false;
        }
    }
    MatchInfo m;
    if (!pattern.match (query, 0, out m))
        return false;
    var from = find (m.fetch (2));
    var to = find (m.fetch (3));
    if (from == null || to == null || from.kind != to.kind)
        return false;
    double amount;
    if (!Calc.evaluate (m.fetch (1), out amount, false))
        return false;
    var base_value = amount * from.factor + from.offset;
    value = (base_value - to.offset) / to.factor;
    text = "%s %s".printf (format (value), to.symbol);
    return true;
}

/* Six significant digits, no trailing zeros, no exponent unless huge. */
public string format (double v) {
    if (v == 0)
        return "0";
    var magnitude = v.abs ();
    var buffer = new char[double.DTOSTR_BUF_SIZE];
    if (magnitude >= 1e15 || magnitude < 1e-6)
        return v.format (buffer, "%.6g");
    var decimals = int.max (0, 5 - (int) Math.floor (Math.log10 (magnitude)));
    var s = v.format (buffer, "%." + decimals.to_string () + "f");
    if ("." in s) {
        while (s.has_suffix ("0"))
            s = s.substring (0, s.length - 1);
        if (s.has_suffix ("."))
            s = s.substring (0, s.length - 1);
    }
    return s;
}

}
