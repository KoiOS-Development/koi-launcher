/* Links ("debian.org", "https://...") and web-search fallbacks, all in the
 * system's default browser. Firefox-family browsers search with their own
 * default engine (`--search`); others get a search URL. */
namespace KoiLauncher {

/* The default browser and how to start it with extra arguments. */
public class Browser : Object {
    public string name;
    public Icon? icon;
    public string[] argv;
    /* Understands `--search <query>` (Firefox, Zen, LibreWolf, ...). */
    public bool firefox_like;

    private const string[] FIREFOX_FAMILY = {
        "firefox", "zen", "librewolf", "floorp", "waterfox", "icecat", "iceweasel", "mullvad"
    };
    /* Search URL for browsers without --search. */
    private const string SEARCH_URL = "https://www.google.com/search?q=";

    public static Browser? find () {
        var info = AppInfo.get_default_for_uri_scheme ("https") as DesktopAppInfo;
        /* Xfce's "Web Browser" (exo-open) only forwards to the browser
         * chosen in Preferred Applications: ask the helper for the real one. */
        if (info == null || info.get_id () == "xfce4-web-browser.desktop") {
            var helper = from_xfce_helper ();
            if (helper != null)
                return helper;
        }
        if (info == null)
            return null;
        var b = new Browser ();
        b.name = info.get_display_name ();
        b.icon = info.get_icon ();
        var flatpak = info.get_string ("X-Flatpak");
        if (flatpak != null)
            b.argv = { "flatpak", "run", flatpak };
        else
            b.argv = { info.get_executable () };
        b.firefox_like = is_firefox (info.get_id () + " " + string.joinv (" ", b.argv));
        return b;
    }

    /* ~/.config/xfce4/helpers.rc names a helper (WebBrowser=custom-WebBrowser)
     * in <data dir>/xfce4/helpers/, whose X-XFCE-Commands is the browser. */
    private static Browser? from_xfce_helper () {
        string? helper_name = null;
        string[] config_dirs = { Environment.get_user_config_dir () };
        foreach (var d in Environment.get_system_config_dirs ())
            config_dirs += d;
        foreach (var dir in config_dirs) {
            var rc = new KeyFile ();
            try {
                /* No group header in helpers.rc: give it one. */
                string text;
                FileUtils.get_contents (Path.build_filename (dir, "xfce4", "helpers.rc"), out text);
                rc.load_from_data ("[helpers]\n" + text, -1, KeyFileFlags.NONE);
                helper_name = rc.get_string ("helpers", "WebBrowser");
                break;
            } catch (Error e) {}
        }
        if (helper_name == null)
            return null;

        string[] data_dirs = { Environment.get_user_data_dir () };
        foreach (var d in Environment.get_system_data_dirs ())
            data_dirs += d;
        foreach (var dir in data_dirs) {
            var path = Path.build_filename (dir, "xfce4", "helpers", helper_name + ".desktop");
            var helper = new KeyFile ();
            try {
                helper.load_from_file (path, KeyFileFlags.NONE);
                string[] argv;
                Shell.parse_argv (helper.get_string ("Desktop Entry", "X-XFCE-Commands").split (";")[0], out argv);
                var b = new Browser ();
                b.argv = argv;
                b.name = helper.get_locale_string ("Desktop Entry", "Name", null);
                var icon = helper.has_key ("Desktop Entry", "Icon")
                    ? helper.get_string ("Desktop Entry", "Icon") : "web-browser";
                b.icon = new ThemedIcon.from_names ({ icon, "web-browser" });
                /* Custom helpers are named after the command
                 * ("app.zen_browser.zen"): use the app's own name if it has
                 * a .desktop file under the icon's or the command's name. */
                foreach (var id in new string[] { icon, Path.get_basename (argv[0]) }) {
                    DesktopAppInfo? app = new DesktopAppInfo (id + ".desktop");
                    if (app != null) {
                        b.name = app.get_display_name ();
                        b.icon = app.get_icon () ?? b.icon;
                        break;
                    }
                }
                b.firefox_like = is_firefox (helper_name + " " + string.joinv (" ", argv));
                return b;
            } catch (Error e) {}
        }
        return null;
    }

    private static bool is_firefox (string text) {
        var t = text.down ();
        foreach (var name in FIREFOX_FAMILY)
            if (name in t)
                return true;
        return false;
    }

    public void search (string query) throws Error {
        string[] args = argv;
        if (firefox_like) {
            args += "--search";
            args += query;
        } else {
            args += SEARCH_URL + Uri.escape_string (query, null, true);
        }
        spawn (args);
    }
}

public class WebProvider : Object, Provider {
    private Regex link = /^([a-z][a-z0-9+.-]*:\/\/\S+|[\w-]+(\.[\w-]+)*\.[a-z]{2,}(:\d+)?(\/\S*)?)$/i;

    public void search (string query, GenericArray<Item> results) {
        if (link.match (query)) {
            var uri = query.contains ("://") ? query : "https://" + query;
            var item = new Item ("link", query);
            item.subtitle = uri;
            item.icon = new ThemedIcon.from_names ({ "web-browser", "web-browser-symbolic" });
            item.accessory = "Link";
            item.section = "Link";
            item.group = Group.TOP;
            item.remember = false;
            item.add (new ItemAction ("Open Link", () => open_uri (uri)));
            item.add (new ItemAction ("Copy Link", () => copy_text (uri)));
            results.add (item);
        }

        var section = "Use “%s” with…".printf (query);
        var browser = Browser.find ();
        if (browser != null) {
            var title = "Search with %s".printf (browser.name);
            var browser_item = fallback (query, section, title,
                browser.icon ?? new ThemedIcon ("web-browser"));
            /* Above Wikipedia. */
            browser_item.score = 1;
            browser_item.add (new ItemAction (title, () => browser.search (query)));
            browser_item.add (new ItemAction ("Copy Query", () => copy_text (query)));
            results.add (browser_item);
        }

        var wiki = "https://en.wikipedia.org/w/index.php?search=" + Uri.escape_string (query, null, true);
        var wiki_item = fallback (query, section, "Search Wikipedia",
            new ThemedIcon.from_names ({ "accessories-dictionary", "accessories-dictionary-symbolic", "web-browser" }));
        wiki_item.add (new ItemAction ("Search Wikipedia", () => open_uri (wiki)));
        wiki_item.add (new ItemAction ("Copy Search Link", () => copy_text (wiki)));
        results.add (wiki_item);
    }

    private Item fallback (string query, string section, string title, Icon icon) {
        var item = new Item ("search:" + title, title);
        item.subtitle = query;
        item.icon = icon;
        item.accessory = "Web";
        item.section = section;
        item.group = Group.FALLBACK;
        item.remember = false;
        return item;
    }
}

}
