/* Saved links, folders and URIs, in ~/.config/koi-launcher/quicklinks.ini:
 *
 *   [Debian Packages]
 *   link=https://packages.debian.org/search?keywords={query}
 *
 * Placeholders: {query} (or {argument}): text typed after the alias
 * ("deb nginx"), or asked for in a form; {clipboard}; {date} (YYYY-MM-DD).
 * In web links they are URL-escaped. Aliases live in Config, like every
 * item's. */
namespace KoiLauncher {

public class QuicklinksProvider : Object, Provider {
    private class Link {
        public string name;
        public string link;
        public string? icon;

        public string id () {
            return "quicklink:" + name;
        }

        public bool takes_argument () {
            return "{query}" in link || "{argument}" in link;
        }
    }

    private GenericArray<Link> links = new GenericArray<Link> ();
    private string path;
    private Config config = Config.get_default ();

    public QuicklinksProvider () {
        path = Path.build_filename (Environment.get_user_config_dir (),
            "koi-launcher", "quicklinks.ini");
        if (!FileUtils.test (path, FileTest.EXISTS))
            seed ();
        reload ();
    }

    /* A few examples on first run, so the file shows how it works. */
    private void seed () {
        var file = new KeyFile ();
        add_link (file, "Debian Packages", "https://packages.debian.org/search?keywords={query}");
        add_link (file, "GitHub Search", "https://github.com/search?q={query}");
        add_link (file, "YouTube", "https://www.youtube.com/results?search_query={query}");
        add_link (file, "Downloads", "~/Downloads");
        try {
            file.set_comment (null, null,
                " Quicklinks for koi-launcher. Placeholders: {query}, {clipboard}, {date}.\n"
                + " Aliases (\"deb nginx\") are set in the launcher: Ctrl+K > Set Alias.");
            DirUtils.create_with_parents (Path.get_dirname (path), 0755);
            file.save_to_file (path);
            config.set_alias ("quicklink:Debian Packages", "deb");
            config.set_alias ("quicklink:GitHub Search", "gh");
            config.set_alias ("quicklink:YouTube", "yt");
        } catch (Error e) {
            warning ("can't write %s: %s", path, e.message);
        }
    }

    private static void add_link (KeyFile file, string name, string link) {
        file.set_string (name, "link", link);
    }

    public void reload () {
        var list = new GenericArray<Link> ();
        var file = new KeyFile ();
        try {
            file.load_from_file (path, KeyFileFlags.NONE);
        } catch (Error e) {
            links = list;
            return;
        }
        foreach (var name in file.get_groups ()) {
            try {
                var l = new Link ();
                l.name = name;
                l.link = file.get_string (name, "link");
                if (file.has_key (name, "icon"))
                    l.icon = file.get_string (name, "icon");
                list.add (l);
            } catch (Error e) {
                warning ("%s [%s]: %s", path, name, e.message);
            }
        }
        list.sort ((a, b) => a.name.collate (b.name));
        links = list;
    }

    public void search (string query, GenericArray<Item> results) {
        /* "gh koi": the alias of a link with {query}, then its argument. */
        var space = query.index_of_char (' ');
        if (space > 0) {
            var alias = query.substring (0, space);
            var argument = query.substring (space + 1).strip ();
            var id = config.id_for_alias (alias);
            var l = id != null ? find (id) : null;
            if (l != null && l.takes_argument () && argument != "") {
                var item = make_item (l, argument);
                item.group = Group.TOP;
                item.section = "Quicklink";
                results.add (item);
            }
        }

        for (int i = 0; i < links.length; i++) {
            var s = Fuzzy.score (query, links[i].name);
            if (s > 0) {
                var item = make_item (links[i], null);
                item.score = s;
                results.add (item);
            }
        }

        var s = Fuzzy.score (query, "Create Quicklink");
        foreach (var keyword in new string[] { "quicklink", "bookmark", "new link" })
            s = double.max (s, 0.8 * Fuzzy.score (query, keyword));
        if (s > 0) {
            var item = create_item ();
            item.score = s;
            results.add (item);
        }
    }

    public void browse (GenericArray<Item> results) {
        results.add (create_item ());
        for (int i = 0; i < links.length; i++)
            results.add (make_item (links[i], null));
    }

    public Item? lookup (string id) {
        if (id == "command:create-quicklink")
            return create_item ();
        var l = find (id);
        return l != null ? make_item (l, null) : null;
    }

    private Link? find (string id) {
        for (int i = 0; i < links.length; i++)
            if (links[i].id () == id)
                return links[i];
        return null;
    }

    private Item create_item () {
        var item = new Item ("command:create-quicklink", "Create Quicklink");
        item.icon = new ThemedIcon.from_names ({ "bookmark-new", "list-add", "list-add-symbolic" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (ItemAction.showing ("Create Quicklink", edit_form (null)));
        return item;
    }

    /* argument: already typed after the alias, or null. */
    private Item make_item (Link l, string? argument) {
        var item = new Item (l.id (), l.name);
        /* Shown while typing: no clipboard read here (see expand). */
        item.subtitle = argument != null ? expand (l.link, argument, false) : l.link;
        item.icon = icon_for (l);
        item.accessory = "Quicklink";
        item.section = "Quicklinks";

        if (argument != null || !l.takes_argument ()) {
            item.add (new ItemAction ("Open %s".printf (l.name), () => open (l, argument)));
        } else {
            var alias = config.alias_of (l.id ());
            /* Enter fills in "gh "; Enter again with nothing typed opens
             * the site itself. */
            var site = base_of (l.link);
            if (alias != null)
                item.add (ItemAction.completing ("Open %s".printf (site_name (site)), alias + " ",
                    () => open_uri (to_uri (site))));
            else
                item.add (ItemAction.showing ("Open %s".printf (l.name), argument_form (l)));
        }
        item.add (new ItemAction ("Copy Link", () => copy_text (expand (l.link, argument ?? ""))))
            .with_shortcut (Gdk.Key.c, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK);
        item.add (ItemAction.showing ("Edit Quicklink…", edit_form (l)));
        item.add (new ItemAction ("Delete Quicklink", () => delete (l)).confirmed ().staying_open ());
        return item;
    }

    private Form argument_form (Link l) {
        var form = new Form (l.name, "Open", (values) => open (l, values["query"]));
        form.add (new FormField ("query", "Query", "", l.link));
        form.hide_after = true;
        return form;
    }

    /* existing: null to create. */
    private Form edit_form (Link? existing) {
        var form = new Form (existing != null ? "Edit Quicklink" : "Create Quicklink",
            existing != null ? "Save" : "Create", (values) => save (existing, values));
        form.add (new FormField ("name", "Name", existing != null ? existing.name : "", "Debian Packages"));
        form.add (new FormField ("link", "Link", existing != null ? existing.link : "",
            "https://packages.debian.org/search?keywords={query}"));
        form.add (new FormField ("alias", "Alias", existing != null ? (config.alias_of (existing.id ()) ?? "") : "",
            "deb (optional)"));
        return form;
    }

    private void save (Link? existing, HashTable<string, string> values) throws Error {
        var name = values["name"].strip ();
        var link = values["link"].strip ();
        if (name == "" || link == "")
            throw new LauncherError.INVALID ("Name and link are required");
        if ("[" in name || "]" in name)
            throw new LauncherError.INVALID ("A name can't contain [ or ]");
        var file = new KeyFile ();
        try {
            file.load_from_file (path, KeyFileFlags.KEEP_COMMENTS);
        } catch (Error e) {}
        if ((existing == null || existing.name != name) && file.has_group (name))
            throw new LauncherError.INVALID ("There is already a quicklink “%s”".printf (name));

        var id = "quicklink:" + name;
        /* Check the alias before writing anything. */
        var alias = values["alias"].strip ().down ();
        var owner = config.id_for_alias (alias);
        if (alias != "" && owner != null && owner != id && (existing == null || owner != existing.id ()))
            throw new LauncherError.INVALID ("“%s” is already the alias of something else".printf (alias));

        if (existing != null && existing.name != name) {
            file.remove_group (existing.name);
            config.rename (existing.id (), id);
        }
        file.set_string (name, "link", link);
        DirUtils.create_with_parents (Path.get_dirname (path), 0755);
        file.save_to_file (path);
        config.set_alias (id, alias);
        reload ();
    }

    private void delete (Link l) throws Error {
        var file = new KeyFile ();
        file.load_from_file (path, KeyFileFlags.KEEP_COMMENTS);
        file.remove_group (l.name);
        file.save_to_file (path);
        config.forget (l.id ());
        reload ();
    }

    /* "https://github.com/search?q={query}" → "https://github.com/";
     * other links lose their placeholders. */
    private static string base_of (string link) {
        var start = link.index_of ("://");
        if (start < 0)
            return link.replace ("{query}", "").replace ("{argument}", "");
        var slash = link.index_of_char ('/', start + 3);
        return slash < 0 ? link : link.substring (0, slash + 1);
    }

    private static string site_name (string site) {
        var start = site.index_of ("://");
        var name = start < 0 ? site : site.substring (start + 3);
        if (name.has_prefix ("www."))
            name = name.substring (4);
        return name.has_suffix ("/") ? name.substring (0, name.length - 1) : name;
    }

    private static bool is_web (string link) {
        return link.has_prefix ("http://") || link.has_prefix ("https://");
    }

    /* with_clipboard: reading the clipboard runs a nested main loop, which
     * handles later keystrokes inside the current one (scrambled text,
     * Enter on stale results): only when opening, and only if needed. */
    private static string expand (string link, string argument, bool with_clipboard = true) {
        var web = is_web (link);
        var clipboard = "{clipboard}";
        if (with_clipboard && "{clipboard}" in link)
            clipboard = Gtk.Clipboard.get_default (Gdk.Display.get_default ()).wait_for_text () ?? "";
        var date = new DateTime.now_local ().format ("%Y-%m-%d");
        return link
            .replace ("{query}", web ? Uri.escape_string (argument, null, true) : argument)
            .replace ("{argument}", web ? Uri.escape_string (argument, null, true) : argument)
            .replace ("{clipboard}", web ? Uri.escape_string (clipboard, null, true) : clipboard)
            .replace ("{date}", date);
    }

    private static string to_uri (string target) {
        if (target.has_prefix ("~/") || target == "~")
            return File.new_for_path (Environment.get_home_dir () + target.substring (1)).get_uri ();
        if (target.has_prefix ("/"))
            return File.new_for_path (target).get_uri ();
        return target;
    }

    private static void open (Link l, string? argument) throws Error {
        open_uri (to_uri (expand (l.link, argument ?? "")));
    }

    private static Icon icon_for (Link l) {
        if (l.icon != null)
            return new ThemedIcon.from_names ({ l.icon, "web-browser" });
        if (is_web (l.link))
            return new ThemedIcon.from_names ({ "web-browser", "web-browser-symbolic" });
        var uri = to_uri (l.link);
        if (uri.has_prefix ("file://")) {
            var file = File.new_for_uri (uri);
            if (file.query_file_type (FileQueryInfoFlags.NONE) == FileType.DIRECTORY)
                return new ThemedIcon.from_names ({ "folder", "folder-symbolic" });
            return new ThemedIcon.from_names ({ "text-x-generic", "text-x-generic-symbolic" });
        }
        /* mailto:, steam://, ...: the icon of the app that opens them. */
        var scheme = Uri.parse_scheme (uri);
        if (scheme != null) {
            var app = AppInfo.get_default_for_uri_scheme (scheme);
            if (app != null && app.get_icon () != null)
                return app.get_icon ();
        }
        return new ThemedIcon.from_names ({ "emblem-symbolic-link", "insert-link" });
    }
}

}
