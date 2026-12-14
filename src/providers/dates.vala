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
namespace KoiLauncher.Dates {

public class Answer {
    public string title;
    public string subtitle;
    /* For "Copy ISO": empty if the answer isn't a date. */
    public string iso = "";
}

private const string[] MONTHS = { "jan", "feb", "mar", "apr", "may", "jun",
                                  "jul", "aug", "sep", "oct", "nov", "dec" };
private const string[] WEEKDAYS = { "monday", "tuesday", "wednesday", "thursday",
                                    "friday", "saturday", "sunday" };

public Answer? evaluate (string query) {
    var q = query.strip ().down ();
    while ("  " in q)
        q = q.replace ("  ", " ");
    try {
        return timestamp (q) ?? time_in (q) ?? count (q) ?? difference (q)
            ?? relative (q) ?? weekday (q) ?? arithmetic (q);
    } catch (RegexError e) {
        return null;
    }
}

/* ---- the forms ---- */

private Answer? timestamp (string q) throws RegexError {
    MatchInfo m;
    if (q == "unix" || q == "timestamp" || q == "epoch") {
        var now = new DateTime.now_local ();
        return answer (now.to_unix ().to_string (), "Unix time now", "");
    }
    if (/^(?:unix|timestamp|epoch|@) ?(\d{1,12})$/.match (q, 0, out m)) {
        var t = new DateTime.from_unix_local (int64.parse (m.fetch (1)));
        if (t == null)
            return null;
        return answer (long_date (t, true), "Unix time %s".printf (m.fetch (1)), t.format_iso8601 ());
    }
    return null;
}

private Answer? time_in (string q) throws RegexError {
    MatchInfo m;
    if (!/^(?:time|date) in (.+)$/.match (q, 0, out m))
        return null;
    var place = m.fetch (1).strip ();
    var zone = find_zone (place);
    if (zone == null)
        return null;
    TimeZone tz;
    try {
        tz = new TimeZone.identifier (zone);
    } catch (Error e) {
        return null;
    }
    var t = new DateTime.now (tz);
    var here = new DateTime.now_local ();
    var hours = (t.get_utc_offset () - here.get_utc_offset ()) / (double) TimeSpan.HOUR;
    var diff = hours == 0 ? "same time as here"
        : "%s%s h from here".printf (hours > 0 ? "+" : "", Units.format (hours));
    return answer (t.format ("%H:%M, %A %-d %B"), "%s · %s".printf (zone.replace ("_", " "), diff),
        t.format_iso8601 ());
}

/* "days until christmas", "weeks since 2026-01-01" */
private Answer? count (string q) throws RegexError {
    MatchInfo m;
    if (!/^(days?|weeks?|months?|hours?) (until|till|to|since|from) (.+)$/.match (q, 0, out m))
        return null;
    var target = parse_date (m.fetch (3));
    if (target == null)
        return null;
    var until = m.fetch (2) != "since" && m.fetch (2) != "from";
    var now = new DateTime.now_local ();
    var today = midnight (now);
    var unit = m.fetch (1);
    if (until && unit.has_prefix ("day") && target.compare (today) < 0 && !(/\d{4}/.match (m.fetch (3))))
        target = target.add_years (1);  /* "christmas" after christmas: next one */
    var span = until ? target.difference (unit.has_prefix ("hour") ? now : today)
                     : (unit.has_prefix ("hour") ? now : today).difference (target);
    return answer (span_text (unit, span, target, today),
        "%s %s".printf (until ? "until" : "since", long_date (target, false)), "");
}

/* "2027-01-01 - today" */
private Answer? difference (string q) throws RegexError {
    MatchInfo m;
    if (!/^(.+?) - (.+)$/.match (q, 0, out m))
        return null;
    var a = parse_date (m.fetch (1));
    var b = parse_date (m.fetch (2));
    if (a == null || b == null)
        return null;
    var days = (int) (a.difference (b) / TimeSpan.DAY);
    return answer ("%d day%s".printf (days, days.abs () == 1 ? "" : "s"),
        "%s to %s%s".printf (long_date (b, false), long_date (a, false), weeks_note (days)), "");
}

/* "in 10 days", "3 weeks ago", "2 months from now" */
private Answer? relative (string q) throws RegexError {
    MatchInfo m;
    int sign;
    string amount;
    if (/^in (\d+ ?[a-z]+)$/.match (q, 0, out m)) {
        sign = 1;
        amount = m.fetch (1);
    } else if (/^(\d+ ?[a-z]+) (ago|from now|later|before|after)$/.match (q, 0, out m)) {
        sign = m.fetch (2) == "ago" || m.fetch (2) == "before" ? -1 : 1;
        amount = m.fetch (1);
    } else {
        return null;
    }
    var now = new DateTime.now_local ();
    var t = shift (now, sign, amount);
    if (t == null)
        return null;
    var timed = is_timed (amount);
    return answer (long_date (t, timed), q, timed ? t.format_iso8601 () : t.format ("%Y-%m-%d"));
}

/* "next friday", "last monday" */
private Answer? weekday (string q) throws RegexError {
    MatchInfo m;
    if (!/^(next|last|this) ([a-z]+)$/.match (q, 0, out m))
        return null;
    var day = weekday_number (m.fetch (2));
    if (day == 0)
        return null;
    var today = midnight (new DateTime.now_local ());
    var delta = day - today.get_day_of_week ();
    if (m.fetch (1) == "last")
        delta = delta >= 0 ? delta - 7 : delta;
    else if (m.fetch (1) == "next")
        delta = delta <= 0 ? delta + 7 : delta;
    var t = today.add_days (delta);
    return answer (long_date (t, false), relative_note (t, today), t.format ("%Y-%m-%d"));
}

/* "today + 30 days", "now - 3h", "tomorrow", "25 dec + 2 weeks" */
private Answer? arithmetic (string q) throws RegexError {
    MatchInfo m;
    if (!/^(.+?)((?: ?[+-] ?\d+ ?[a-z]+)*)$/.match (q, 0, out m))
        return null;
    var start = m.fetch (1).strip ();
    var t = parse_date (start);
    if (t == null)
        return null;
    var steps = m.fetch (2);
    /* A bare date is only worth showing for the words. */
    if (steps == "" && !(start in new string[] { "today", "now", "tomorrow", "yesterday", "christmas", "new year" }))
        return null;
    var timed = start == "now";
    MatchInfo s;
    var step = /([+-]) ?(\d+ ?[a-z]+)/;
    step.match (steps, 0, out s);
    while (s.matches ()) {
        t = shift (t, s.fetch (1) == "+" ? 1 : -1, s.fetch (2));
        if (t == null)
            return null;
        timed = timed || is_timed (s.fetch (2));
        s.next ();
    }
    var today = midnight (new DateTime.now_local ());
    return answer (long_date (t, timed), relative_note (midnight (t), today),
        timed ? t.format_iso8601 () : t.format ("%Y-%m-%d"));
}

/* ---- pieces ---- */

private DateTime? parse_date (string text) {
    var s = text.strip ();
    var now = new DateTime.now_local ();
    var today = midnight (now);
    switch (s) {
    case "now": return now;
    case "today": return today;
    case "tomorrow": return today.add_days (1);
    case "yesterday": return today.add_days (-1);
    case "christmas":
    case "xmas":
        return next_yearly (today, 12, 25);
    case "new year":
    case "new years":
    case "new year's":
        return next_yearly (today, 1, 1);
    }
    MatchInfo m;
    {
        if (/^(\d{4})-(\d{1,2})-(\d{1,2})$/.match (s, 0, out m))
            return make (int.parse (m.fetch (1)), int.parse (m.fetch (2)), int.parse (m.fetch (3)));
        if (/^(\d{1,2}) ([a-z]+)\.?,? ?(\d{4})?$/.match (s, 0, out m)) {
            var month = month_number (m.fetch (2));
            var year = m.fetch (3) != null && m.fetch (3) != "" ? int.parse (m.fetch (3)) : today.get_year ();
            return month > 0 ? make (year, month, int.parse (m.fetch (1))) : null;
        }
        if (/^([a-z]+)\.? (\d{1,2})(?:st|nd|rd|th)?,? ?(\d{4})?$/.match (s, 0, out m)) {
            var month = month_number (m.fetch (1));
            var year = m.fetch (3) != null && m.fetch (3) != "" ? int.parse (m.fetch (3)) : today.get_year ();
            return month > 0 ? make (year, month, int.parse (m.fetch (2))) : null;
        }
    }
    return null;
}

private DateTime? make (int year, int month, int day) {
    if (month < 1 || month > 12 || day < 1 || day > 31 || year < 1 || year > 9999)
        return null;
    return new DateTime.local (year, month, day, 0, 0, 0);
}

private DateTime next_yearly (DateTime today, int month, int day) {
    var t = new DateTime.local (today.get_year (), month, day, 0, 0, 0);
    return t.compare (today) < 0 ? t.add_years (1) : t;
}

private DateTime midnight (DateTime t) {
    return new DateTime.local (t.get_year (), t.get_month (), t.get_day_of_month (), 0, 0, 0);
}

private int month_number (string name) {
    if (name.length < 3)
        return 0;
    for (int i = 0; i < MONTHS.length; i++)
        if (name.has_prefix (MONTHS[i]))
            return i + 1;
    return 0;
}

private int weekday_number (string name) {
    if (name.length < 3)
        return 0;
    for (int i = 0; i < WEEKDAYS.length; i++)
        if (WEEKDAYS[i].has_prefix (name))
            return i + 1;
    return 0;
}

/* "30 days", "3h", "2 weeks", "1 month", "5 min" */
private DateTime? shift (DateTime t, int sign, string amount) {
    MatchInfo m;
    if (!/^(\d+) ?([a-z]+)$/.match (amount, 0, out m))
        return null;
    var n = sign * int.parse (m.fetch (1));
    var unit = m.fetch (2);
    if (unit in new string[] { "d", "day", "days" })
        return t.add_days (n);
    if (unit in new string[] { "w", "wk", "wks", "week", "weeks" })
        return t.add_weeks (n);
    if (unit in new string[] { "mo", "mon", "month", "months" })
        return t.add_months (n);
    if (unit in new string[] { "y", "yr", "yrs", "year", "years" })
        return t.add_years (n);
    if (unit in new string[] { "h", "hr", "hrs", "hour", "hours" })
        return t.add_hours (n);
    if (unit in new string[] { "m", "min", "mins", "minute", "minutes" })
        return t.add_minutes (n);
    return null;
}

private bool is_timed (string amount) {
    return /^\d+ ?(h|hrs?|hours?|m|mins?|minutes?)$/.match (amount);
}

private string long_date (DateTime t, bool with_time) {
    return t.format (with_time ? "%A, %-d %B %Y, %H:%M" : "%A, %-d %B %Y");
}

private string relative_note (DateTime day, DateTime today) {
    var days = (int) (day.difference (today) / TimeSpan.DAY);
    if (days == 0)
        return "today";
    if (days == 1)
        return "tomorrow";
    if (days == -1)
        return "yesterday";
    return days > 0 ? "in %d days%s".printf (days, weeks_note (days))
                    : "%d days ago%s".printf (-days, weeks_note (days));
}

private string weeks_note (int days) {
    var d = days.abs ();
    if (d < 14)
        return "";
    return d % 7 == 0 ? " (%d weeks)".printf (d / 7)
                      : " (%d weeks %d days)".printf (d / 7, d % 7);
}

private string span_text (string unit, TimeSpan span, DateTime target, DateTime today) {
    if (unit.has_prefix ("hour")) {
        var h = (int) (span / TimeSpan.HOUR);
        return "%d hour%s".printf (h, h.abs () == 1 ? "" : "s");
    }
    var days = (int) (span / TimeSpan.DAY);
    if (unit.has_prefix ("week"))
        return "%s weeks".printf (Units.format (days / 7.0));
    if (unit.has_prefix ("month")) {
        var months = (target.get_year () - today.get_year ()) * 12 + target.get_month () - today.get_month ();
        return "%d month%s".printf (months.abs (), months.abs () == 1 ? "" : "s");
    }
    return "%d day%s".printf (days, days.abs () == 1 ? "" : "s");
}

private Answer answer (string title, string subtitle, string iso) {
    var a = new Answer ();
    a.title = title;
    a.subtitle = subtitle;
    a.iso = iso;
    return a;
}

/* "tokyo" → Asia/Tokyo, "new york" → America/New_York, "utc" → UTC. */
private string? find_zone (string place) {
    var wanted = place.replace (" ", "_").down ();
    if (wanted == "utc" || wanted == "gmt")
        return "UTC";
    string text;
    try {
        FileUtils.get_contents ("/usr/share/zoneinfo/tzdata.zi", out text);
    } catch (Error e) {
        return null;
    }
    /* Zone and link lines: "Z Asia/Tokyo ...", "L Asia/Kolkata Asia/Calcutta". */
    foreach (var line in text.split ("\n")) {
        var parts = line.split (" ");
        string? name = null;
        if (parts.length >= 2 && parts[0] == "Z")
            name = parts[1];
        else if (parts.length >= 3 && parts[0] == "L")
            name = parts[2];
        if (name == null)
            continue;
        var city = name.substring (name.last_index_of_char ('/') + 1).down ();
        if (city == wanted || name.down () == wanted)
            return name;
    }
    return null;
}

}
