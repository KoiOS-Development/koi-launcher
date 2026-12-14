namespace KoiLauncher {

public AppLaunchContext launch_context () {
    return Gdk.Display.get_default ().get_app_launch_context ();
}

/* Start a program without waiting for it. */
public void spawn (string[] argv) throws Error {
    Process.spawn_async (null, argv, null, SpawnFlags.SEARCH_PATH, null, null);
}

public void open_uri (string uri) throws Error {
    AppInfo.launch_default_for_uri (uri, launch_context ());
}

/* Must run before the window hides: on Wayland only a focused window may
 * set the clipboard. The app keeps running, so the text stays available. */
public void copy_text (string text) {
    var clipboard = Gtk.Clipboard.get_default (Gdk.Display.get_default ());
    clipboard.set_text (text, -1);
    clipboard.store ();
}

/* Files for pasting into a file manager (x-special/gnome-copied-files),
 * a terminal or an editor (their paths as text). */
public void copy_files (string[] uris) {
    copied_uris = uris;
    Gtk.TargetEntry[] targets = {
        { "x-special/gnome-copied-files", 0, 0 },
        { "text/uri-list", 0, 1 },
        { "UTF8_STRING", 0, 2 },
        { "text/plain;charset=utf-8", 0, 2 },
        { "text/plain", 0, 2 },
    };
    var clipboard = Gtk.Clipboard.get_default (Gdk.Display.get_default ());
    clipboard.set_with_data (targets, (c, data, info, user) => {
        switch (info) {
        case 0:
            data.set (data.get_target (), 8, ("copy\n" + string.joinv ("\n", copied_uris)).data);
            break;
        case 1:
            data.set_uris (copied_uris);
            break;
        default:
            string[] paths = {};
            foreach (var uri in copied_uris)
                paths += File.new_for_uri (uri).get_path () ?? uri;
            data.set_text (string.joinv ("\n", paths), -1);
            break;
        }
    }, (c, user) => {}, null);
    clipboard.store ();
}

string[] copied_uris;

/* Pasting means faking Ctrl+V in the app below: X11 with xdotool. */
public bool can_paste () {
    return Gdk.Display.get_default () is Gdk.X11.Display && have_program ("xdotool");
}

/* Press Ctrl+V once the window has hidden and focus is back in the app
 * (call after putting something in the clipboard). */
public void paste_soon () {
    Timeout.add (150, () => {
        try {
            spawn ({ "xdotool", "key", "--clearmodifiers", "ctrl+v" });
        } catch (Error e) {
            warning ("paste: %s", e.message);
        }
        return Source.REMOVE;
    });
}

/* ~/Documents/a.txt */
public string tilde_path (string path) {
    var home = Environment.get_home_dir ();
    if (path == home)
        return "~";
    if (path.has_prefix (home + "/"))
        return "~" + path.substring (home.length);
    return path;
}

/* "Today at 14:05", "Yesterday at 09:12", "Mon 3 Nov at 18:40". */
public string friendly_time (int64 seconds) {
    var then = new DateTime.from_unix_local (seconds);
    var days = day_difference (then);
    var clock = then.format ("%H:%M");
    if (days == 0)
        return "Today at " + clock;
    if (days == 1)
        return "Yesterday at " + clock;
    if (days < 7)
        return then.format ("%A at ") + clock;
    var now = new DateTime.now_local ();
    if (then.get_year () == now.get_year ())
        return then.format ("%e %b at ").strip () + " " + clock;
    return then.format ("%e %b %Y").strip ();
}

/* Days between that date and today, by calendar day. */
public int day_difference (DateTime then) {
    var now = new DateTime.now_local ();
    var a = new DateTime.local (now.get_year (), now.get_month (), now.get_day_of_month (), 0, 0, 0);
    var b = new DateTime.local (then.get_year (), then.get_month (), then.get_day_of_month (), 0, 0, 0);
    return (int) (a.difference (b) / TimeSpan.DAY);
}

/* Section header for something dated: Today, Yesterday, This Week, ...
 * Called for every entry of a list, so it compares with today's midnight
 * (worked out once a minute) instead of making dates. */
public string date_section (int64 seconds) {
    var now = get_real_time () / 1000000;
    if (now - midnight_checked > 60) {
        var n = new DateTime.now_local ();
        midnight = new DateTime.local (n.get_year (), n.get_month (), n.get_day_of_month (), 0, 0, 0).to_unix ();
        midnight_checked = now;
    }
    if (seconds >= midnight)
        return "Today";
    /* Days are 86400 s except around DST changes: close enough for a header. */
    var days = (midnight - seconds) / 86400 + 1;
    if (days <= 1)
        return "Yesterday";
    if (days < 7)
        return "This Week";
    if (days < 31)
        return "This Month";
    return "Older";
}

int64 midnight;
int64 midnight_checked;

public bool have_program (string name) {
    return Environment.find_program_in_path (name) != null;
}

}
