/* Clipboard History: everything copied (text, links, emails, colours,
 * files, images), with the app it came from, in
 * $XDG_DATA_HOME/koi-launcher/clipboard/ (history.ini + images/).
 *
 * The launcher runs in the background, so it can watch the clipboard all
 * the time, but only on X11: a Wayland client only hears about clipboard
 * changes while it has focus. Copies marked secret by password managers
 * (x-kde-passwordManagerHint) are skipped. */
namespace KoiLauncher {

public enum ClipKind {
    TEXT, LINK, EMAIL, COLOR, FILES, IMAGE;

    public string to_key () {
        switch (this) {
        case LINK: return "link";
        case EMAIL: return "email";
        case COLOR: return "color";
        case FILES: return "files";
        case IMAGE: return "image";
        default: return "text";
        }
    }

    public static ClipKind from_key (string key) {
        switch (key) {
        case "link": return LINK;
        case "email": return EMAIL;
        case "color": return COLOR;
        case "files": return FILES;
        case "image": return IMAGE;
        default: return TEXT;
        }
    }

    public string label () {
        switch (this) {
        case LINK: return "Link";
        case EMAIL: return "Email";
        case COLOR: return "Color";
        case FILES: return "Files";
        case IMAGE: return "Image";
        default: return "Text";
        }
    }
}

public class ClipEntry {
    public string id;
    public ClipKind kind;
    /* The text; for FILES one URI per line; for IMAGE the PNG's name. */
    public string text;
    public string? app;
    public int64 time;
    public bool pinned;
    /* Images only. */
    public int width;
    public int height;
    public string? hash;
    /* casefold()ed text, for searching. */
    public string folded;
    /* Worked out on first display. */
    public string? title;
    public Icon? icon;
}

/* The watcher and the store: one per process, alive while hidden. */
public class ClipboardHistory : Object {
    private const int MAX_ENTRIES = 500;
    /* Bigger copies are left out (a whole log file, say). */
    private const int MAX_TEXT = 256 * 1024;

    private static ClipboardHistory? instance;
    public GenericArray<ClipEntry> entries = new GenericArray<ClipEntry> ();
    private string dir;
    private Gtk.Clipboard clipboard;
    private HashTable<string, string>? wm_classes;
    private uint pending;

    public static ClipboardHistory get_default () {
        if (instance == null)
            instance = new ClipboardHistory ();
        return instance;
    }

    private ClipboardHistory () {
        dir = Path.build_filename (Environment.get_user_data_dir (), "koi-launcher", "clipboard");
        load ();
        clipboard = Gtk.Clipboard.get_default (Gdk.Display.get_default ());
        clipboard.owner_change.connect (() => {
            /* Some apps set the clipboard several times in a row. */
            if (pending != 0)
                Source.remove (pending);
            pending = Timeout.add (120, () => {
                pending = 0;
                clipboard.request_targets (on_targets);
                return Source.REMOVE;
            });
        });
    }

    public string image_path (ClipEntry e) {
        return Path.build_filename (dir, "images", e.text);
    }

    /* ---- watching ---- */

    private void on_targets (Gtk.Clipboard c, Gdk.Atom[]? atoms) {
        if (atoms == null || atoms.length == 0)
            return;
        foreach (var atom in atoms)
            if (atom.name () == "x-kde-passwordManagerHint")
                return;
        /* Who copied: the active window now, not when the data arrives. */
        var app = active_app ();
        if (Gtk.targets_include_uri (atoms)) {
            c.request_uris ((c2, uris) => {
                if (uris != null && uris.length > 0 && all_local (uris))
                    add_text (ClipKind.FILES, string.joinv ("\n", uris), app);
                else
                    c.request_text ((c3, text) => add_copied_text (text, app));
            });
        } else if (Gtk.targets_include_text (atoms)) {
            c.request_text ((c2, text) => add_copied_text (text, app));
        } else if (Gtk.targets_include_image (atoms, false)) {
            c.request_image ((c2, pixbuf) => {
                if (pixbuf != null)
                    add_image (pixbuf, app);
            });
        }
    }

    private static bool all_local (string[] uris) {
        foreach (var uri in uris)
            if (!uri.has_prefix ("file://"))
                return false;
        return true;
    }

    private void add_copied_text (string? text, string? app) {
        if (text == null || text.strip () == "" || text.length > MAX_TEXT)
            return;
        add_text (classify (text), text, app);
    }

    private void add_text (ClipKind kind, string text, string? app) {
        /* Copied again: move it to the top, keeping where it came from. */
        for (int i = 0; i < entries.length; i++) {
            var old = entries[i];
            if (old.kind != ClipKind.IMAGE && old.text == text) {
                old.time = now ();
                entries.remove_index (i);
                entries.insert (0, old);
                save ();
                return;
            }
        }
        var e = new ClipEntry ();
        e.id = new_id ();
        e.kind = kind;
        e.text = text;
        e.app = app;
        e.time = now ();
        e.folded = text.casefold ();
        entries.insert (0, e);
        trim ();
        save ();
    }

    private void add_image (Gdk.Pixbuf pixbuf, string? app) {
        var hash = Checksum.compute_for_data (ChecksumType.SHA1, pixbuf.get_pixels_with_length ());
        for (int i = 0; i < entries.length; i++) {
            var old = entries[i];
            if (old.kind == ClipKind.IMAGE && old.hash == hash) {
                old.time = now ();
                entries.remove_index (i);
                entries.insert (0, old);
                save ();
                return;
            }
        }
        var e = new ClipEntry ();
        e.id = new_id ();
        e.kind = ClipKind.IMAGE;
        e.text = e.id + ".png";
        e.app = app;
        e.time = now ();
        e.width = pixbuf.width;
        e.height = pixbuf.height;
        e.hash = hash;
        e.folded = "image";
        try {
            DirUtils.create_with_parents (Path.build_filename (dir, "images"), 0700);
            pixbuf.save (image_path (e), "png");
        } catch (Error err) {
            warning ("can't save copied image: %s", err.message);
            return;
        }
        entries.insert (0, e);
        trim ();
        save ();
    }

    private static int64 now () {
        return get_real_time () / 1000000;
    }

    private string new_id () {
        return get_real_time ().to_string ();
    }

    /* Oldest unpinned entries go first. */
    private void trim () {
        for (int i = entries.length - 1; i >= 0 && entries.length > MAX_ENTRIES; i--)
            if (!entries[i].pinned)
                remove_at (i);
    }

    private void remove_at (int i) {
        var e = entries[i];
        if (e.kind == ClipKind.IMAGE)
            FileUtils.unlink (image_path (e));
        entries.remove_index (i);
    }

    public void remove (ClipEntry e) {
        for (int i = 0; i < entries.length; i++)
            if (entries[i] == e) {
                remove_at (i);
                break;
            }
        save ();
    }

    public void clear_unpinned () {
        for (int i = entries.length - 1; i >= 0; i--)
            if (!entries[i].pinned)
                remove_at (i);
        save ();
    }

    public void set_pinned (ClipEntry e, bool pinned) {
        e.pinned = pinned;
        save ();
    }

    /* Put an entry back on the clipboard (the watcher then moves it up). */
    public void copy (ClipEntry e) {
        switch (e.kind) {
        case ClipKind.FILES:
            copy_files (e.text.split ("\n"));
            break;
        case ClipKind.IMAGE:
            try {
                var pixbuf = new Gdk.Pixbuf.from_file (image_path (e));
                clipboard.set_image (pixbuf);
                clipboard.store ();
            } catch (Error err) {
                warning ("can't load %s: %s", image_path (e), err.message);
            }
            break;
        default:
            copy_text (e.text);
            break;
        }
    }

    /* ---- the copying app ---- */

    /* Desktop file id of the active window's app, or its WM_CLASS. X11 only. */
    private string? active_app () {
        var display = Gdk.Display.get_default () as Gdk.X11.Display;
        if (display == null)
            return null;
        var root = display.get_default_screen ().get_root_window ();
        var xid = (X.Window) cardinal (root, "_NET_ACTIVE_WINDOW", "WINDOW");
        /* 0, or one of ours (the launcher stays "active" after hiding). */
        if (xid == 0)
            return null;
        var known = Gdk.X11.Window.lookup_for_display (display, xid);
        if (known != null && known.get_window_type () != Gdk.WindowType.FOREIGN)
            return null;
        var window = new Gdk.X11.Window.foreign_for_display (display, xid);
        if (window == null)
            return null;
        Gdk.Atom type;
        int format;
        uint8[] data;
        display.error_trap_push ();
        var ok = Gdk.property_get (window, Gdk.Atom.intern ("WM_CLASS", false),
            Gdk.Atom.intern ("STRING", false), 0, 1024, 0, out type, out format, out data);
        display.error_trap_pop_ignored ();
        if (!ok || data.length == 0)
            return null;
        /* Two NUL-terminated strings: instance, class. */
        var instance_name = (string) data;
        var class_name = instance_name.length + 1 < data.length
            ? (string) ((uint8*) data + instance_name.length + 1) : instance_name;
        return app_for_class (instance_name, class_name) ?? class_name;
    }

    /* A 32-bit property: GDK hands those over as longs. */
    private static ulong cardinal (Gdk.Window window, string property, string type_name) {
        Gdk.Atom type;
        int format;
        uint8[] data;
        if (!Gdk.property_get (window, Gdk.Atom.intern (property, false), Gdk.Atom.intern (type_name, false),
                0, 1, 0, out type, out format, out data) || data.length < sizeof (ulong))
            return 0;
        return *((ulong*) data);
    }

    private string? app_for_class (string instance_name, string class_name) {
        if (wm_classes == null) {
            wm_classes = new HashTable<string, string> (str_hash, str_equal);
            foreach (var info in AppInfo.get_all ()) {
                var desktop = info as DesktopAppInfo;
                if (desktop == null)
                    continue;
                var id = desktop.get_id ();
                var wm = desktop.get_startup_wm_class ();
                if (wm != null)
                    wm_classes[wm.down ()] = id;
                var base_name = id.has_suffix (".desktop") ? id.substring (0, id.length - 8) : id;
                if (!wm_classes.contains (base_name.down ()))
                    wm_classes[base_name.down ()] = id;
                /* org.gnome.Nautilus: also "nautilus". */
                var dot = base_name.last_index_of_char ('.');
                if (dot >= 0 && !wm_classes.contains (base_name.substring (dot + 1).down ()))
                    wm_classes[base_name.substring (dot + 1).down ()] = id;
                var exe = info.get_executable ();
                if (exe != null && !wm_classes.contains (Path.get_basename (exe).down ()))
                    wm_classes[Path.get_basename (exe).down ()] = id;
            }
        }
        return wm_classes[class_name.down ()] ?? wm_classes[instance_name.down ()];
    }

    /* ---- storage ---- */

    private string index_path () {
        return Path.build_filename (dir, "history.ini");
    }

    private void load () {
        var file = new KeyFile ();
        try {
            file.load_from_file (index_path (), KeyFileFlags.NONE);
        } catch (Error e) {
            return;
        }
        foreach (var group in file.get_groups ()) {
            try {
                var e = new ClipEntry ();
                e.id = group;
                e.kind = ClipKind.from_key (file.get_string (group, "kind"));
                e.text = file.get_string (group, "text");
                e.app = file.has_key (group, "app") ? file.get_string (group, "app") : null;
                e.time = file.get_int64 (group, "time");
                e.pinned = file.has_key (group, "pinned") && file.get_boolean (group, "pinned");
                if (e.kind == ClipKind.IMAGE) {
                    e.width = file.get_integer (group, "width");
                    e.height = file.get_integer (group, "height");
                    e.hash = file.get_string (group, "hash");
                    e.folded = "image";
                } else {
                    e.folded = e.text.casefold ();
                }
                entries.add (e);
            } catch (Error err) {
                warning ("clipboard history: %s", err.message);
            }
        }
        entries.sort ((a, b) => a.time > b.time ? -1 : (a.time < b.time ? 1 : 0));
    }

    private void save () {
        var file = new KeyFile ();
        for (int i = 0; i < entries.length; i++) {
            var e = entries[i];
            file.set_string (e.id, "kind", e.kind.to_key ());
            file.set_string (e.id, "text", e.text);
            if (e.app != null)
                file.set_string (e.id, "app", e.app);
            file.set_int64 (e.id, "time", e.time);
            if (e.pinned)
                file.set_boolean (e.id, "pinned", true);
            if (e.kind == ClipKind.IMAGE) {
                file.set_integer (e.id, "width", e.width);
                file.set_integer (e.id, "height", e.height);
                file.set_string (e.id, "hash", e.hash);
            }
        }
        try {
            /* What people copy is private: only the user may read it. */
            DirUtils.create_with_parents (dir, 0700);
            file.save_to_file (index_path ());
            FileUtils.chmod (index_path (), 0600);
        } catch (Error e) {
            warning ("can't save %s: %s", index_path (), e.message);
        }
    }

    /* ---- what was copied ---- */

    public static ClipKind classify (string text) {
        var t = text.strip ();
        if ("\n" in t || t.length > 2048)
            return ClipKind.TEXT;
        Gdk.RGBA color;
        if (parse_color (t, out color))
            return ClipKind.COLOR;
        if (Regex.match_simple ("^(https?|ftp)://[^\\s]+$|^www\\.[^\\s]+\\.[a-z]{2,}[^\\s]*$", t,
                RegexCompileFlags.CASELESS, 0))
            return ClipKind.LINK;
        if (Regex.match_simple ("^(mailto:)?[^@\\s]+@[^@\\s]+\\.[a-z]{2,}$", t, RegexCompileFlags.CASELESS, 0))
            return ClipKind.EMAIL;
        return ClipKind.TEXT;
    }

    /* #rgb, #rgba, #rrggbb, #rrggbbaa, rgb()/rgba(), hsl()/hsla(). Colour
     * names ("red") are left as text. */
    public static bool parse_color (string text, out Gdk.RGBA color) {
        color = { 0, 0, 0, 1 };
        var t = text.strip ().down ();
        if (Regex.match_simple ("^#([0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$", t)) {
            var hex = t.substring (1);
            if (hex.length <= 4) {
                var b = new StringBuilder ();
                for (int i = 0; i < hex.length; i++)
                    b.append_c (hex[i]).append_c (hex[i]);
                hex = b.str;
            }
            color.red = hex_byte (hex, 0) / 255.0;
            color.green = hex_byte (hex, 2) / 255.0;
            color.blue = hex_byte (hex, 4) / 255.0;
            color.alpha = hex.length == 8 ? hex_byte (hex, 6) / 255.0 : 1;
            return true;
        }
        MatchInfo m;
        var number = "\\s*([0-9.]+)(%?)\\s*";
        var sep = "[,\\s]";
        var pattern = "^(rgba?|hsla?)\\(%s%s%s%s%s(?:[,/]%s)?\\)$".printf (number, sep, number, sep, number, number);
        try {
            if (!new Regex (pattern.replace ("([0-9.]+)", "([0-9.]+)(?:deg)?")).match (t, 0, out m))
                return false;
        } catch (RegexError e) {
            return false;
        }
        var fn = m.fetch (1);
        double[] v = new double[4];
        bool[] percent = new bool[4];
        for (int i = 0; i < 4; i++) {
            var s = m.fetch (2 + 2 * i);
            v[i] = s != null && s != "" ? double.parse (s) : (i == 3 ? 1 : 0);
            percent[i] = m.fetch (3 + 2 * i) == "%";
        }
        var alpha = percent[3] ? v[3] / 100 : v[3];
        if (fn.has_prefix ("rgb")) {
            color.red = percent[0] ? v[0] / 100 : v[0] / 255;
            color.green = percent[1] ? v[1] / 100 : v[1] / 255;
            color.blue = percent[2] ? v[2] / 100 : v[2] / 255;
        } else {
            hsl_to_rgb (v[0], v[1] / 100, v[2] / 100, out color.red, out color.green, out color.blue);
        }
        color.alpha = alpha.clamp (0, 1);
        return color.red <= 1 && color.green <= 1 && color.blue <= 1;
    }

    private static int hex_byte (string hex, int at) {
        return (int) uint64.parse (hex.substring (at, 2), 16);
    }

    private static void hsl_to_rgb (double h, double s, double l, out double r, out double g, out double b) {
        h = ((h % 360) + 360) % 360 / 360;
        if (s == 0) {
            r = g = b = l;
            return;
        }
        var q = l < 0.5 ? l * (1 + s) : l + s - l * s;
        var p = 2 * l - q;
        r = hue (p, q, h + 1.0 / 3);
        g = hue (p, q, h);
        b = hue (p, q, h - 1.0 / 3);
    }

    private static double hue (double p, double q, double t) {
        if (t < 0) t += 1;
        if (t > 1) t -= 1;
        if (t < 1.0 / 6) return p + (q - p) * 6 * t;
        if (t < 0.5) return q;
        if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
        return p;
    }

    public static string to_hex (Gdk.RGBA c) {
        var hex = "#%02X%02X%02X".printf (byte_of (c.red), byte_of (c.green), byte_of (c.blue));
        return c.alpha < 1 ? hex + "%02X".printf (byte_of (c.alpha)) : hex;
    }

    public static string to_rgb (Gdk.RGBA c) {
        if (c.alpha < 1)
            return "rgba(%d, %d, %d, %s)".printf (byte_of (c.red), byte_of (c.green), byte_of (c.blue),
                short_number (c.alpha));
        return "rgb(%d, %d, %d)".printf (byte_of (c.red), byte_of (c.green), byte_of (c.blue));
    }

    public static string to_hsl (Gdk.RGBA c) {
        var max = double.max (c.red, double.max (c.green, c.blue));
        var min = double.min (c.red, double.min (c.green, c.blue));
        var l = (max + min) / 2;
        double h = 0, s = 0;
        if (max != min) {
            var d = max - min;
            s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
            if (max == c.red)
                h = (c.green - c.blue) / d + (c.green < c.blue ? 6 : 0);
            else if (max == c.green)
                h = (c.blue - c.red) / d + 2;
            else
                h = (c.red - c.green) / d + 4;
            h *= 60;
        }
        var hsl = "%d, %d%%, %d%%".printf ((int) Math.round (h), (int) Math.round (s * 100), (int) Math.round (l * 100));
        if (c.alpha < 1)
            return "hsla(%s, %s)".printf (hsl, short_number (c.alpha));
        return "hsl(%s)".printf (hsl);
    }

    private static int byte_of (double v) {
        return (int) Math.round (v.clamp (0, 1) * 255);
    }

    private static string short_number (double v) {
        var s = "%.2f".printf (v);
        while (s.has_suffix ("0"))
            s = s.substring (0, s.length - 1);
        return s.has_suffix (".") ? s.substring (0, s.length - 1) : s;
    }
}

public class ClipboardProvider : Object, Provider {
    private const string[] FILTERS = {
        "All Types", "Text Only", "Images Only", "Files Only", "Links Only", "Emails Only", "Colors Only"
    };

    private ClipboardHistory store;
    private int filter;
    private bool paste_works = can_paste ();

    public ClipboardProvider () {
        store = ClipboardHistory.get_default ();
    }

    public string scope_title () {
        return "Clipboard History";
    }

    public string scope_placeholder () {
        return "Type to filter entries…";
    }

    public bool detail_view () {
        return true;
    }

    public string[] filters () {
        return FILTERS;
    }

    public void set_filter (int index) {
        filter = index;
    }

    public void search (string query, GenericArray<Item> results) {
        var score = Fuzzy.score (query, "Clipboard History");
        foreach (var word in new string[] { "paste", "copied", "copy" })
            score = double.max (score, 0.8 * Fuzzy.score (query, word));
        if (score > 0) {
            var item = command_item ();
            item.score = score;
            results.add (item);
        }

        /* Copied things that match, under their own header above the
         * web searches (not mixed into "Results": they'd crowd out apps). */
        if (query.char_count () < 2)
            return;
        var words = query.casefold ().split_set (" \t");
        int found = 0;
        for (int i = 0; i < store.entries.length && found < 3; i++) {
            var e = store.entries[i];
            if (e.kind == ClipKind.IMAGE || !matches (e, words))
                continue;
            var item = make_item (e);
            item.group = Group.FALLBACK;
            item.section = "Clipboard History";
            item.accessory = friendly_time (e.time);
            item.score = 2 - found * 0.01;
            results.add (item);
            found++;
        }
    }

    public Item? lookup (string id) {
        return id == "command:clipboard" ? command_item () : null;
    }

    private Item command_item () {
        var item = new Item ("command:clipboard", "Clipboard History");
        item.icon = new ThemedIcon.from_names ({ "edit-paste", "edit-paste-symbolic" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (ItemAction.opening ("Open Clipboard History", this));
        return item;
    }

    public void browse_scope (GenericArray<Item> results) {
        search_scope ("", results);
    }

    public void search_scope (string query, GenericArray<Item> results) {
        var words = query.casefold ().split_set (" \t");
        /* Pinned first, then newest first. */
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < store.entries.length; i++) {
                var e = store.entries[i];
                if (e.pinned != (pass == 0) || !passes_filter (e) || !matches (e, words))
                    continue;
                results.add (make_item (e));
            }
        }
    }

    private bool passes_filter (ClipEntry e) {
        switch (filter) {
        case 1: return e.kind != ClipKind.IMAGE && e.kind != ClipKind.FILES;
        case 2: return e.kind == ClipKind.IMAGE;
        case 3: return e.kind == ClipKind.FILES;
        case 4: return e.kind == ClipKind.LINK;
        case 5: return e.kind == ClipKind.EMAIL;
        case 6: return e.kind == ClipKind.COLOR;
        default: return true;
        }
    }

    private static bool matches (ClipEntry e, string[] words) {
        foreach (var w in words)
            if (w != "" && !(w in e.folded))
                return false;
        return true;
    }

    private Item make_item (ClipEntry e) {
        if (e.title == null)
            e.title = title_of (e);
        if (e.icon == null)
            e.icon = icon_of (e);
        var item = new Item ("clip:" + e.id, e.title);
        item.section = e.pinned ? "Pinned" : date_section (e.time);
        item.customizable = false;
        item.remember = false;
        item.icon = e.icon;
        item.detail = () => detail (e);

        if (paste_works)
            item.add (new ItemAction ("Paste to Active App", () => {
                store.copy (e);
                paste_soon ();
            }));
        item.add (new ItemAction ("Copy to Clipboard", () => store.copy (e)));
        switch (e.kind) {
        case ClipKind.LINK:
            var uri = e.text.strip ();
            if (!uri.contains ("://"))
                uri = "https://" + uri;
            item.add (new ItemAction ("Open in Browser", () => open_uri (uri))
                .with_shortcut (Gdk.Key.o, Gdk.ModifierType.CONTROL_MASK));
            break;
        case ClipKind.EMAIL:
            var address = e.text.strip ();
            item.add (new ItemAction ("Send Email", () => open_uri (
                address.has_prefix ("mailto:") ? address : "mailto:" + address))
                .with_shortcut (Gdk.Key.o, Gdk.ModifierType.CONTROL_MASK));
            break;
        case ClipKind.FILES:
            var uris = e.text.split ("\n");
            item.add (new ItemAction ("Open", () => {
                foreach (var u in uris)
                    open_uri (u);
            }).with_shortcut (Gdk.Key.o, Gdk.ModifierType.CONTROL_MASK));
            item.add (new ItemAction ("Show in Folder", () => show_in_folder (uris))
                .with_shortcut (Gdk.Key.o, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
            break;
        case ClipKind.IMAGE:
            var path = store.image_path (e);
            item.add (new ItemAction ("Open in Image Viewer", () => open_uri (File.new_for_path (path).get_uri ()))
                .with_shortcut (Gdk.Key.o, Gdk.ModifierType.CONTROL_MASK));
            break;
        case ClipKind.COLOR:
            Gdk.RGBA c;
            ClipboardHistory.parse_color (e.text, out c);
            var hex = ClipboardHistory.to_hex (c);
            var rgb = ClipboardHistory.to_rgb (c);
            var hsl = ClipboardHistory.to_hsl (c);
            item.add (new ItemAction ("Copy as HEX", () => copy_text (hex)));
            item.add (new ItemAction ("Copy as RGB", () => copy_text (rgb)));
            item.add (new ItemAction ("Copy as HSL", () => copy_text (hsl)));
            break;
        default:
            break;
        }
        item.add (new ItemAction (e.pinned ? "Unpin Entry" : "Pin Entry",
            () => store.set_pinned (e, !e.pinned)).staying_open ()
            .with_shortcut (Gdk.Key.p, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        item.add (new ItemAction ("Delete Entry", () => store.remove (e)).staying_open ()
            .with_shortcut (Gdk.Key.x, Gdk.ModifierType.CONTROL_MASK));
        item.add (new ItemAction ("Delete All Unpinned Entries", () => store.clear_unpinned ())
            .staying_open ().confirmed ()
            .with_shortcut (Gdk.Key.x, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        return item;
    }

    private static string title_of (ClipEntry e) {
        switch (e.kind) {
        case ClipKind.IMAGE:
            return "Image (%d×%d)".printf (e.width, e.height);
        case ClipKind.FILES:
            var uris = e.text.split ("\n");
            var name = File.new_for_uri (uris[0]).get_basename () ?? uris[0];
            return uris.length == 1 ? name : "%s and %d more".printf (name, uris.length - 1);
        default:
            /* The first line with something on it (without splitting a
             * long text into all its lines). */
            int start = 0;
            while (start < e.text.length) {
                var end = e.text.index_of_char ('\n', start);
                if (end < 0)
                    end = e.text.length;
                var t = e.text.substring (start, int.min (end - start, 1200)).strip ();
                if (t != "")
                    return t.char_count () > 200 ? t.substring (0, t.index_of_nth_char (200)) : t;
                start = end + 1;
            }
            return e.text;
        }
    }

    private Icon icon_of (ClipEntry e) {
        switch (e.kind) {
        case ClipKind.COLOR:
            Gdk.RGBA c;
            ClipboardHistory.parse_color (e.text, out c);
            return swatch (c, 20);
        case ClipKind.LINK:
            return new ThemedIcon.from_names ({ "insert-link-symbolic", "web-browser-symbolic" });
        case ClipKind.EMAIL:
            return new ThemedIcon.from_names ({ "mail-unread-symbolic", "mail-send-symbolic" });
        case ClipKind.IMAGE:
            return new ThemedIcon.from_names ({ "image-x-generic-symbolic", "image-x-generic" });
        case ClipKind.FILES:
            var file = File.new_for_uri (e.text.split ("\n")[0]);
            if (FileUtils.test (file.get_path () ?? "", FileTest.IS_DIR))
                return new ThemedIcon.from_names ({ "folder-symbolic", "folder" });
            bool uncertain;
            return ContentType.get_symbolic_icon (ContentType.guess (file.get_basename (), null, out uncertain));
        default:
            return new ThemedIcon.from_names ({ "insert-text-symbolic", "text-x-generic-symbolic" });
        }
    }

    private Gtk.Widget detail (ClipEntry e) {
        var d = new DetailView ();
        switch (e.kind) {
        case ClipKind.IMAGE:
            try {
                d.set_image (new Gdk.Pixbuf.from_file (store.image_path (e)));
            } catch (Error err) {
                d.set_text ("The image is missing:\n" + store.image_path (e), false);
            }
            break;
        case ClipKind.COLOR:
            Gdk.RGBA c;
            ClipboardHistory.parse_color (e.text, out c);
            var image = new Gtk.Image.from_pixbuf (swatch (c, 120, 6));
            image.valign = Gtk.Align.CENTER;
            image.vexpand = true;
            d.set_preview (image);
            break;
        case ClipKind.FILES:
            string[] paths = {};
            foreach (var uri in e.text.split ("\n"))
                paths += tilde_path (File.new_for_uri (uri).get_path () ?? uri);
            d.set_text (string.joinv ("\n", paths));
            break;
        default:
            d.set_text (e.text, e.kind == ClipKind.TEXT);
            break;
        }

        add_app_row (d, e.app);
        d.add_row ("Content type", e.kind.label ());
        switch (e.kind) {
        case ClipKind.IMAGE:
            d.add_row ("Dimensions", "%d×%d".printf (e.width, e.height));
            var info = file_info (store.image_path (e));
            if (info != null)
                d.add_row ("Image size", human_size (info.get_size ()));
            break;
        case ClipKind.COLOR:
            Gdk.RGBA c;
            ClipboardHistory.parse_color (e.text, out c);
            d.add_row ("HEX", ClipboardHistory.to_hex (c));
            d.add_row ("RGB", ClipboardHistory.to_rgb (c));
            d.add_row ("HSL", ClipboardHistory.to_hsl (c));
            break;
        case ClipKind.FILES:
            var uris = e.text.split ("\n");
            if (uris.length == 1) {
                var info = file_info (File.new_for_uri (uris[0]).get_path () ?? "");
                if (info != null && info.get_file_type () != FileType.DIRECTORY)
                    d.add_row ("Size", human_size (info.get_size ()));
            } else {
                d.add_row ("Files", uris.length.to_string ());
            }
            break;
        case ClipKind.LINK:
            var uri = e.text.strip ();
            try {
                var host = Uri.parse (uri.contains ("://") ? uri : "https://" + uri, UriFlags.NONE).get_host ();
                d.add_row ("Site", host);
            } catch (Error err) {}
            break;
        default:
            d.add_row ("Characters", e.text.char_count ().to_string ());
            d.add_row ("Words", count_words (e.text).to_string ());
            break;
        }
        d.add_row ("Copied", friendly_time (e.time));
        d.show_all ();
        return d;
    }

    private static FileInfo? file_info (string path) {
        try {
            return File.new_for_path (path).query_info ("standard::size,standard::type",
                FileQueryInfoFlags.NONE);
        } catch (Error e) {
            return null;
        }
    }

    private static void add_app_row (DetailView d, string? app) {
        if (app == null)
            return;
        var info = new DesktopAppInfo (app);
        if (info != null)
            d.add_row ("Application", info.get_display_name (), info.get_icon ());
        else
            d.add_row ("Application", app);
    }

    private static int count_words (string text) {
        int n = 0;
        foreach (var w in text.split_set (" \t\n\r"))
            if (w != "")
                n++;
        return n;
    }
}

/* Thunar and friends select the files in their folder over D-Bus; other
 * file managers just open the folder. */
public void show_in_folder (string[] uris) throws Error {
    try {
        var bus = Bus.get_sync (BusType.SESSION);
        bus.call_sync ("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
            "org.freedesktop.FileManager1", "ShowItems",
            new Variant ("(^ass)", uris, ""), null, DBusCallFlags.NONE, 2000);
    } catch (Error e) {
        var parent = File.new_for_uri (uris[0]).get_parent ();
        if (parent != null)
            open_uri (parent.get_uri ());
    }
}

}
