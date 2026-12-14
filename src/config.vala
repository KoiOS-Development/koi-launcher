/* Aliases and hotkeys for items, by item id, in
 * ~/.config/koi-launcher/shortcuts.ini:
 *
 *   [aliases]
 *   app:org.xfce.mousepad.desktop=mp
 *   [hotkeys]
 *   app:org.xfce.mousepad.desktop=<Super>m
 *
 * An alias typed exactly puts its item first; quicklinks also take their
 * argument after it ("gh koi"). A hotkey is an Xfce keyboard shortcut
 * (xfce4-keyboard-shortcuts, /commands/custom/<accel>) running
 * `koi-launcher --run <id>`, so it works while the window is closed;
 * xfsettingsd applies it at once. */
namespace KoiLauncher {

public class Config : Object {
    private static Config? instance;
    private KeyFile file = new KeyFile ();
    private string path;

    public static Config get_default () {
        if (instance == null)
            instance = new Config ();
        return instance;
    }

    private Config () {
        path = Path.build_filename (Environment.get_user_config_dir (),
            "koi-launcher", "shortcuts.ini");
        reload ();
    }

    public void reload () {
        file = new KeyFile ();
        try {
            file.load_from_file (path, KeyFileFlags.KEEP_COMMENTS);
        } catch (Error e) {}
    }

    /* ---- aliases ---- */

    public string? alias_of (string id) {
        return value_of ("aliases", id);
    }

    public string? id_for_alias (string alias) {
        var wanted = alias.strip ().down ();
        if (wanted == "" || !file.has_group ("aliases"))
            return null;
        try {
            foreach (var id in file.get_keys ("aliases"))
                if (file.get_string ("aliases", id).down () == wanted)
                    return id;
        } catch (Error e) {}
        return null;
    }

    /* Empty removes it. */
    public void set_alias (string id, string alias) throws Error {
        var a = alias.strip ().down ();
        if (" " in a)
            throw new LauncherError.INVALID ("An alias is one word");
        var owner = id_for_alias (a);
        if (owner != null && owner != id)
            throw new LauncherError.INVALID ("“%s” is already the alias of something else".printf (a));
        put ("aliases", id, a == "" ? null : a);
    }

    /* ---- hotkeys ---- */

    public static bool hotkeys_supported () {
        return have_program ("xfconf-query");
    }

    public string? hotkey_of (string id) {
        return value_of ("hotkeys", id);
    }

    /* accel: GTK accelerator name ("<Super>m"); empty removes it. */
    public void set_hotkey (string id, string accel) throws Error {
        var old = hotkey_of (id);
        if (accel != "") {
            var used = shortcut_command (accel);
            if (used != null && !used.has_suffix (" --run " + Shell.quote (id)))
                throw new LauncherError.INVALID ("%s already runs “%s”".printf (
                    label_of (accel), used));
            xfconf ({ "-p", "/commands/custom/" + accel, "-n", "-t", "string",
                      "-s", "%s --run %s".printf (Shell.quote (executable ()), Shell.quote (id)) });
        }
        if (old != null && old != accel)
            xfconf ({ "-p", "/commands/custom/" + old, "-r" });
        put ("hotkeys", id, accel == "" ? null : accel);
    }

    /* A new id for an item (a renamed quicklink) keeps its alias and hotkey. */
    public void rename (string old_id, string new_id) throws Error {
        var alias = alias_of (old_id);
        var hotkey = hotkey_of (old_id);
        if (alias != null) {
            put ("aliases", old_id, null);
            put ("aliases", new_id, alias);
        }
        if (hotkey != null) {
            set_hotkey (old_id, "");
            set_hotkey (new_id, hotkey);
        }
    }

    public void forget (string id) throws Error {
        put ("aliases", id, null);
        if (hotkey_of (id) != null)
            set_hotkey (id, "");
    }

    public static string label_of (string accel) {
        uint key;
        Gdk.ModifierType mods;
        Gtk.accelerator_parse (accel, out key, out mods);
        return Gtk.accelerator_get_label (key, mods);
    }

    /* What an Xfce shortcut runs, or the window-manager action it does. */
    private static string? shortcut_command (string accel) {
        foreach (var prefix in new string[] { "/commands/custom/", "/xfwm4/custom/" }) {
            string output;
            int status;
            try {
                Process.spawn_sync (null,
                    { "xfconf-query", "-c", "xfce4-keyboard-shortcuts", "-p", prefix + accel },
                    null, SpawnFlags.SEARCH_PATH | SpawnFlags.STDERR_TO_DEV_NULL,
                    null, out output, null, out status);
                if (status == 0 && output.strip () != "")
                    return output.strip ();
            } catch (Error e) {}
        }
        return null;
    }

    private static void xfconf (string[] args) throws Error {
        string[] argv = { "xfconf-query", "-c", "xfce4-keyboard-shortcuts" };
        foreach (var a in args)
            argv += a;
        string errors;
        int status;
        Process.spawn_sync (null, argv, null, SpawnFlags.SEARCH_PATH,
            null, null, out errors, out status);
        if (status != 0)
            throw new LauncherError.INVALID ("xfconf-query: %s".printf (errors.strip ()));
    }

    private static string executable () {
        try {
            return FileUtils.read_link ("/proc/self/exe");
        } catch (Error e) {
            return "koi-launcher";
        }
    }

    /* ---- file ---- */

    private string? value_of (string group, string id) {
        try {
            var v = file.get_string (group, id);
            return v != "" ? v : null;
        } catch (Error e) {
            return null;
        }
    }

    private void put (string group, string id, string? value) throws Error {
        if (value != null)
            file.set_string (group, id, value);
        else if (file.has_group (group) && file.has_key (group, id))
            file.remove_key (group, id);
        DirUtils.create_with_parents (Path.get_dirname (path), 0755);
        file.save_to_file (path);
    }
}

}
