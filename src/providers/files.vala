/* File Search: the launcher's own index of the home folder, kept in
 * memory. A thread walks the tree (skipping hidden folders and build
 * clutter); file monitors on every indexed folder schedule a new walk
 * when something changes, so results stay live without a database.
 * Searching matches file names; a query with "/" matches the path. */
namespace KoiLauncher {

public class IndexedFile {
    public string path;
    public string name;
    public string folded_name;
    public bool is_dir;
    public int64 mtime;
    /* Set while searching. */
    public double score;
}

public class FileIndex : Object {
    /* A home this big is unusual; past it, results are partial. */
    private const int MAX_FILES = 300000;
    private const int MAX_MONITORS = 4000;
    private const string[] SKIP = {
        "node_modules", "__pycache__", "site-packages", "venv", ".venv", "target",
        "snap", "lost+found"
    };

    private static FileIndex? instance;
    public GenericArray<IndexedFile> files = new GenericArray<IndexedFile> ();
    public bool ready { get; private set; }
    private HashTable<string, FileMonitor> monitors = new HashTable<string, FileMonitor> (str_hash, str_equal);
    private bool scanning;
    private bool again;
    private uint pending;

    public static FileIndex get_default () {
        if (instance == null)
            instance = new FileIndex ();
        return instance;
    }

    private FileIndex () {
        rescan ();
    }

    /* Walk again in a moment (several changes usually come together). */
    public void schedule () {
        if (pending != 0)
            Source.remove (pending);
        pending = Timeout.add_seconds (2, () => {
            pending = 0;
            rescan ();
            return Source.REMOVE;
        });
    }

    private void rescan () {
        if (scanning) {
            again = true;
            return;
        }
        scanning = true;
        var root = Environment.get_home_dir ();
        new Thread<void*> ("file-index", () => {
            var found = new GenericArray<IndexedFile> ();
            var dirs = new GenericArray<string> ();
            walk (root, found, dirs);
            Idle.add (() => {
                files = found;
                ready = true;
                scanning = false;
                watch (dirs);
                if (again) {
                    again = false;
                    rescan ();
                }
                return Source.REMOVE;
            });
            return null;
        });
    }

    private static void walk (string root, GenericArray<IndexedFile> found, GenericArray<string> dirs) {
        var queue = new Queue<string> ();
        queue.push_tail (root);
        dirs.add (root);
        while (!queue.is_empty () && found.length < MAX_FILES) {
            var dir = queue.pop_head ();
            try {
                var e = File.new_for_path (dir).enumerate_children (
                    "standard::name,standard::type,standard::is-hidden,standard::is-backup,time::modified",
                    FileQueryInfoFlags.NOFOLLOW_SYMLINKS);
                FileInfo? info;
                while ((info = e.next_file ()) != null) {
                    var name = info.get_name ();
                    if (info.get_is_hidden () || info.get_is_backup () || name in SKIP)
                        continue;
                    var f = new IndexedFile ();
                    f.path = Path.build_filename (dir, name);
                    f.name = name;
                    f.folded_name = name.casefold ();
                    f.is_dir = info.get_file_type () == FileType.DIRECTORY;
                    f.mtime = (int64) info.get_attribute_uint64 ("time::modified");
                    found.add (f);
                    if (f.is_dir) {
                        queue.push_tail (f.path);
                        dirs.add (f.path);
                    }
                }
            } catch (Error err) {
                /* Unreadable folder: skip it. */
            }
        }
    }

    /* Monitors are made here, on the main thread, so they report to it. */
    private void watch (GenericArray<string> dirs) {
        var keep = new HashTable<string, FileMonitor> (str_hash, str_equal);
        for (int i = 0; i < dirs.length && keep.size () < MAX_MONITORS; i++) {
            var dir = dirs[i];
            var monitor = monitors[dir];
            if (monitor == null) {
                try {
                    monitor = File.new_for_path (dir).monitor_directory (FileMonitorFlags.WATCH_MOVES);
                    monitor.changed.connect ((file, other, event) => {
                        if (event != FileMonitorEvent.CHANGES_DONE_HINT && event != FileMonitorEvent.ATTRIBUTE_CHANGED
                            && event != FileMonitorEvent.CHANGED)
                            schedule ();
                    });
                } catch (Error e) {
                    continue;
                }
            }
            keep[dir] = monitor;
        }
        monitors.foreach ((dir, monitor) => {
            if (!keep.contains (dir))
                monitor.cancel ();
        });
        monitors = keep;
    }

    public void forget (string path) {
        for (int i = files.length - 1; i >= 0; i--)
            if (files[i].path == path || files[i].path.has_prefix (path + "/"))
                files.remove_index (i);
    }
}

public class FilesProvider : Object, Provider {
    private const string[] FILTERS = { "All Kinds", "Folders", "Documents", "Images", "Audio & Video", "Code" };
    private const int MAX_RESULTS = 60;

    private FileIndex index;
    private int filter;

    public FilesProvider () {
        index = FileIndex.get_default ();
    }

    public string scope_title () {
        return "Search Files";
    }

    public string scope_placeholder () {
        return "Search files and folders in your home…";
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
        var score = Fuzzy.score (query, "Search Files");
        foreach (var word in new string[] { "find", "files", "documents", "folders" })
            score = double.max (score, 0.8 * Fuzzy.score (query, word));
        if (score > 0) {
            var item = command_item ();
            item.score = score;
            results.add (item);
        }
    }

    public Item? lookup (string id) {
        if (id == "command:files")
            return command_item ();
        return null;
    }

    private Item command_item () {
        var item = new Item ("command:files", "Search Files");
        item.icon = new ThemedIcon.from_names ({ "system-file-manager", "folder-saved-search", "system-search" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (ItemAction.opening ("Search Files", this));
        return item;
    }

    /* Before typing: files used recently (GTK's recent list), then what
     * changed lately in the index. */
    public void browse_scope (GenericArray<Item> results) {
        var seen = new GenericSet<string> (str_hash, str_equal);
        var recent = Gtk.RecentManager.get_default ().get_items ();
        recent.sort ((a, b) => {
            var d = b.get_modified () - a.get_modified ();
            return d > 0 ? 1 : (d < 0 ? -1 : 0);
        });
        foreach (var info in recent) {
            if (results.length >= 20)
                break;
            if (!info.is_local () || !info.exists ())
                continue;
            var path = File.new_for_uri (info.get_uri ()).get_path ();
            if (path == null || path in seen)
                continue;
            var f = new IndexedFile ();
            f.path = path;
            f.name = Path.get_basename (path);
            f.is_dir = FileUtils.test (path, FileTest.IS_DIR);
            f.mtime = info.get_modified ();
            if (!passes_filter (f))
                continue;
            seen.add (path);
            var item = make_item (f);
            item.section = "Recent Files";
            results.add (item);
        }

        /* Only in the user's own folders: elsewhere it's mostly programs
         * writing their state. */
        string[] places = {};
        UserDirectory[] dirs = {
            UserDirectory.DESKTOP, UserDirectory.DOCUMENTS, UserDirectory.DOWNLOAD,
            UserDirectory.MUSIC, UserDirectory.PICTURES, UserDirectory.VIDEOS
        };
        foreach (var d in dirs) {
            var dir = Environment.get_user_special_dir (d);
            if (dir != null && dir != Environment.get_home_dir ())
                places += dir + "/";
        }
        var changed = new GenericArray<IndexedFile> ();
        for (int i = 0; i < index.files.length; i++) {
            var f = index.files[i];
            if (f.is_dir || !passes_filter (f) || f.path in seen)
                continue;
            foreach (var place in places)
                if (f.path.has_prefix (place)) {
                    changed.add (f);
                    break;
                }
        }
        changed.sort ((a, b) => a.mtime > b.mtime ? -1 : (a.mtime < b.mtime ? 1 : 0));
        for (int i = 0; i < changed.length && i < 30; i++) {
            var item = make_item (changed[i]);
            item.section = "Recently Changed";
            results.add (item);
        }
    }

    public void search_scope (string query, GenericArray<Item> results) {
        var q = query.casefold ();
        var by_path = "/" in q;
        var scored = new GenericArray<IndexedFile> ();
        /* Subsequence matching over a huge index would lag: big homes get
         * substring matching only. */
        var loose = index.files.length < 60000;
        for (int i = 0; i < index.files.length; i++) {
            var f = index.files[i];
            double s;
            if (by_path) {
                var p = tilde_path (f.path).casefold ();
                s = q in p ? (p.has_suffix (q) ? 0.9 : 0.7) : 0;
            } else if (loose) {
                s = Fuzzy.score_folded (q, f.folded_name);
            } else {
                s = q in f.folded_name ? (f.folded_name.has_prefix (q) ? 0.9 : 0.7) : 0;
            }
            if (s < 0.3 || !passes_filter (f))
                continue;
            /* Recently changed and shallow paths first among equals. */
            var age_days = (get_real_time () / 1000000 - f.mtime) / 86400.0;
            s += 0.05 / (1 + age_days / 30) - 0.004 * f.path.split ("/").length;
            f.score = s;
            scored.add (f);
        }
        scored.sort ((a, b) => {
            var d = b.score - a.score;
            return d > 0 ? 1 : (d < 0 ? -1 : 0);
        });
        for (int i = 0; i < scored.length && i < MAX_RESULTS; i++) {
            var item = make_item (scored[i]);
            item.section = "Files";
            results.add (item);
        }
    }

    private bool passes_filter (IndexedFile f) {
        if (filter == 0)
            return true;
        if (filter == 1)
            return f.is_dir;
        if (f.is_dir)
            return false;
        var dot = f.name.last_index_of_char ('.');
        var ext = dot > 0 ? f.name.substring (dot + 1).down () : "";
        switch (filter) {
        case 2:
            return ext in new string[] { "pdf", "odt", "ods", "odp", "doc", "docx", "xls", "xlsx", "ppt",
                "pptx", "txt", "md", "rtf", "epub", "csv", "tex" };
        case 3:
            return ext in new string[] { "png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "tif", "tiff",
                "heic", "avif", "xcf", "kra", "ico" };
        case 4:
            return ext in new string[] { "mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "mp4", "mkv",
                "webm", "avi", "mov", "m4v" };
        case 5:
            return ext in new string[] { "vala", "c", "h", "cpp", "hpp", "py", "js", "ts", "tsx", "jsx",
                "rs", "go", "java", "kt", "rb", "php", "sh", "lua", "css", "scss", "html", "json", "toml",
                "yaml", "yml", "xml", "sql", "zig", "swift", "cs", "build", "ini", "conf" };
        default:
            return true;
        }
    }

    private Item make_item (IndexedFile f) {
        var path = f.path;
        var item = new Item ("file:" + path, f.name);
        item.subtitle = tilde_path (Path.get_dirname (path));
        item.customizable = false;
        item.remember = false;
        item.icon = icon_for (f);
        item.detail = () => detail (f);
        var uri = File.new_for_path (path).get_uri ();
        item.add (new ItemAction ("Open", () => {
            open_uri (uri);
            Gtk.RecentManager.get_default ().add_item (uri);
        }));
        item.add (new ItemAction ("Show in Folder", () => show_in_folder ({ uri })));
        item.add (new ItemAction ("Copy Path", () => copy_text (path))
            .with_shortcut (Gdk.Key.c, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        item.add (new ItemAction (f.is_dir ? "Copy Folder" : "Copy File", () => copy_files ({ uri }))
            .with_shortcut (Gdk.Key.c, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.MOD1_MASK));
        if (have_program ("xfce4-terminal") || have_program ("x-terminal-emulator")) {
            var dir = f.is_dir ? path : Path.get_dirname (path);
            item.add (new ItemAction ("Open Terminal Here", () => {
                if (have_program ("xfce4-terminal"))
                    spawn ({ "xfce4-terminal", "--working-directory=" + dir });
                else
                    Process.spawn_async (dir, { "x-terminal-emulator" }, null, SpawnFlags.SEARCH_PATH, null, null);
            }).with_shortcut (Gdk.Key.t, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        }
        item.add (new ItemAction ("Move to Trash", () => {
            File.new_for_path (path).trash ();
            index.forget (path);
        }).staying_open ().confirmed ()
            .with_shortcut (Gdk.Key.x, Gdk.ModifierType.CONTROL_MASK));
        return item;
    }

    private static Icon icon_for (IndexedFile f) {
        if (f.is_dir) {
            var special = special_folder_icon (f.path);
            return new ThemedIcon.from_names ({ special ?? "folder", "folder" });
        }
        bool uncertain;
        var type = ContentType.guess (f.name, null, out uncertain);
        return ContentType.get_icon (type);
    }

    private static string? special_folder_icon (string path) {
        UserDirectory[] dirs = {
            UserDirectory.DESKTOP, UserDirectory.DOCUMENTS, UserDirectory.DOWNLOAD, UserDirectory.MUSIC,
            UserDirectory.PICTURES, UserDirectory.PUBLIC_SHARE, UserDirectory.TEMPLATES, UserDirectory.VIDEOS
        };
        string[] icons = {
            "user-desktop", "folder-documents", "folder-download", "folder-music",
            "folder-pictures", "folder-publicshare", "folder-templates", "folder-videos"
        };
        for (int i = 0; i < dirs.length; i++)
            if (Environment.get_user_special_dir (dirs[i]) == path)
                return icons[i];
        return null;
    }

    private Gtk.Widget detail (IndexedFile f) {
        var d = new DetailView ();
        var file = File.new_for_path (f.path);
        FileInfo? info = null;
        try {
            info = file.query_info ("standard::*,time::modified,time::created,unix::mode", FileQueryInfoFlags.NONE);
        } catch (Error e) {}
        var type = info != null ? info.get_content_type () : null;
        var size = info != null ? info.get_size () : 0;

        if (f.is_dir) {
            d.set_text (folder_listing (file), false);
        } else if (type != null && ContentType.is_a (type, "image/*") && size < 40 * 1024 * 1024
                   && preview_image (d, f.path)) {
            /* shown */
        } else if (type != null && ContentType.is_a (type, "text/plain") && size < 4 * 1024 * 1024) {
            d.set_text (head (file));
        } else {
            d.set_icon (info != null && info.get_icon () != null ? info.get_icon () : icon_for (f));
        }

        d.add_row ("Name", f.name);
        d.add_row ("Where", tilde_path (Path.get_dirname (f.path)));
        if (type != null)
            d.add_row ("Kind", ContentType.get_description (type));
        if (!f.is_dir && info != null)
            d.add_row ("Size", human_size (size));
        if (info != null) {
            var modified = info.get_modification_date_time ();
            if (modified != null)
                d.add_row ("Modified", friendly_time (modified.to_unix ()));
            var created = info.get_creation_date_time ();
            if (created != null)
                d.add_row ("Created", friendly_time (created.to_unix ()));
        }
        d.show_all ();
        return d;
    }

    private static bool preview_image (DetailView d, string path) {
        try {
            /* Load small: a 50-megapixel photo would take a while. */
            d.set_image (new Gdk.Pixbuf.from_file_at_scale (path, 330, 220, true));
            return true;
        } catch (Error e) {
            return false;
        }
    }

    /* The first lines of a text file. */
    private static string head (File file) {
        try {
            var stream = new DataInputStream (file.read ());
            var b = new StringBuilder ();
            for (int i = 0; i < 60; i++) {
                var line = stream.read_line_utf8 ();
                if (line == null)
                    break;
                b.append (line.length > 400 ? line.substring (0, line.index_of_nth_char (300)) : line).append_c ('\n');
            }
            return b.str;
        } catch (Error e) {
            return "";
        }
    }

    private static string folder_listing (File dir) {
        var names = new GenericArray<string> ();
        int total = 0;
        try {
            var e = dir.enumerate_children ("standard::name,standard::type,standard::is-hidden", FileQueryInfoFlags.NONE);
            FileInfo? info;
            while ((info = e.next_file ()) != null) {
                if (info.get_is_hidden ())
                    continue;
                total++;
                if (names.length < 200)
                    names.add (info.get_name () + (info.get_file_type () == FileType.DIRECTORY ? "/" : ""));
            }
        } catch (Error err) {
            return err.message;
        }
        if (total == 0)
            return "Empty folder";
        names.sort ((a, b) => a.collate (b));
        var b = new StringBuilder ();
        for (int i = 0; i < names.length; i++)
            b.append (names[i]).append_c ('\n');
        if (total > names.length)
            b.append ("… %d more\n".printf (total - names.length));
        return b.str;
    }
}

}
