/* Notes: quick Markdown notes, one file each in
 * $XDG_DATA_HOME/koi-launcher/notes/<n>.md. The first line is the
 * title. "Create Note" opens a small floating editor (NoteWindow) that
 * saves as you type; notes are found in root search and in "Search Notes". */
namespace KoiLauncher {

public class Note {
    public string path;
    public string text;
    public int64 mtime;

    public string id () {
        return "note:" + Path.get_basename (path);
    }

    public string title () {
        return title_of (text);
    }

    public static string title_of (string text) {
        foreach (var line in text.split ("\n")) {
            var t = line.strip ();
            while (t.has_prefix ("#"))
                t = t.substring (1);
            t = t.strip ();
            if (t != "")
                return t.length > 200 ? t.substring (0, t.index_of_nth_char (120)) : t;
        }
        return "Untitled Note";
    }
}

public class NoteStore : Object {
    private static NoteStore? instance;
    public string dir;
    public GenericArray<Note> notes = new GenericArray<Note> ();

    public static NoteStore get_default () {
        if (instance == null)
            instance = new NoteStore ();
        return instance;
    }

    private NoteStore () {
        dir = Path.build_filename (Environment.get_user_data_dir (), "koi-launcher", "notes");
        reload ();
    }

    private uint64 dir_mtime = uint64.MAX;

    /* Each time the window opens: only if the folder changed (saving a
     * note replaces its file, which changes the folder too). */
    public void reload () {
        uint64 mtime = 0;
        try {
            var info = File.new_for_path (dir).query_info ("time::modified,time::modified-usec",
                FileQueryInfoFlags.NONE);
            mtime = info.get_attribute_uint64 ("time::modified") * 1000000
                + info.get_attribute_uint32 ("time::modified-usec");
        } catch (Error e) {}
        if (mtime == dir_mtime)
            return;
        dir_mtime = mtime;
        notes = new GenericArray<Note> ();
        try {
            var e = File.new_for_path (dir).enumerate_children ("standard::name,time::modified",
                FileQueryInfoFlags.NONE);
            FileInfo? info;
            while ((info = e.next_file ()) != null) {
                if (!info.get_name ().has_suffix (".md"))
                    continue;
                var note = new Note ();
                note.path = Path.build_filename (dir, info.get_name ());
                note.mtime = (int64) info.get_attribute_uint64 ("time::modified");
                try {
                    FileUtils.get_contents (note.path, out note.text);
                } catch (Error err) {
                    continue;
                }
                notes.add (note);
            }
        } catch (Error e) {
            /* No notes yet. */
        }
        notes.sort ((a, b) => a.mtime > b.mtime ? -1 : (a.mtime < b.mtime ? 1 : 0));
    }

    public Note? find (string id) {
        for (int i = 0; i < notes.length; i++)
            if (notes[i].id () == id)
                return notes[i];
        return null;
    }

    /* A path for a new note (not written until it has text). */
    public string new_path () {
        for (int n = (int) (get_real_time () / 1000000); ; n++) {
            var path = Path.build_filename (dir, "%d.md".printf (n));
            if (!FileUtils.test (path, FileTest.EXISTS))
                return path;
        }
    }

    public void save (string path, string text) {
        try {
            if (text.strip () == "") {
                FileUtils.unlink (path);
            } else {
                DirUtils.create_with_parents (dir, 0700);
                FileUtils.set_contents (path, text);
            }
        } catch (Error e) {
            warning ("can't save note %s: %s", path, e.message);
        }
    }

    public void remove (Note note) {
        FileUtils.unlink (note.path);
        NoteWindow.closed_elsewhere (note.path);
        reload ();
    }
}

/* A floating editor for one note. Saves half a second after typing
 * stops, and on close; an emptied note is deleted. Light Markdown
 * styling: headings, **bold**, *italic*, `code`, list markers, [ ] boxes.
 *
 *   window.koi-note
 *     headerbar (title = the note's first line; buttons: new, delete)
 *     scrolledwindow > textview.note
 */
public class NoteWindow : Gtk.Window {
    private static GenericArray<NoteWindow> windows = new GenericArray<NoteWindow> ();

    public string note_path;
    private Gtk.TextView view;
    private Gtk.HeaderBar header;
    private uint save_timer;
    private bool highlighting;

    /* The note's window if it's open, else a new one. path null: a new note. */
    public static void show_note (Gtk.Application app, string? path) {
        if (path != null) {
            for (int i = 0; i < windows.length; i++)
                if (windows[i].note_path == path) {
                    windows[i].present ();
                    return;
                }
        }
        var window = new NoteWindow (app, path ?? NoteStore.get_default ().new_path ());
        windows.add (window);
        window.show_all ();
        window.present ();
    }

    /* Deleted from the launcher: close without saving it back. */
    public static void closed_elsewhere (string path) {
        for (int i = 0; i < windows.length; i++)
            if (windows[i].note_path == path) {
                var w = windows[i];
                w.note_path = "";
                w.destroy ();
                return;
            }
    }

    private NoteWindow (Gtk.Application app, string path) {
        Object (application: app, type: Gtk.WindowType.TOPLEVEL);
        this.note_path = path;
        get_style_context ().add_class ("koi-note");
        set_default_size (460, 520);
        set_keep_above (true);
        type_hint = Gdk.WindowTypeHint.DIALOG;
        icon_name = "accessories-text-editor";

        header = new Gtk.HeaderBar ();
        header.show_close_button = true;
        var add_button = new Gtk.Button.from_icon_name ("list-add-symbolic", Gtk.IconSize.BUTTON);
        add_button.tooltip_text = "New Note (Ctrl+N)";
        add_button.clicked.connect (() => show_note (application, null));
        header.pack_start (add_button);
        var delete_button = new Gtk.Button.from_icon_name ("user-trash-symbolic", Gtk.IconSize.BUTTON);
        delete_button.tooltip_text = "Delete Note";
        delete_button.clicked.connect (delete_note);
        header.pack_end (delete_button);
        set_titlebar (header);

        view = new Gtk.TextView ();
        view.wrap_mode = Gtk.WrapMode.WORD_CHAR;
        view.left_margin = view.right_margin = 20;
        view.top_margin = view.bottom_margin = 16;
        view.pixels_below_lines = 2;
        view.get_style_context ().add_class ("note");
        var buffer = view.buffer;
        buffer.create_tag ("h1", "scale", 1.6, "weight", Pango.Weight.BOLD, "pixels-below-lines", 6);
        buffer.create_tag ("h2", "scale", 1.3, "weight", Pango.Weight.BOLD, "pixels-below-lines", 4);
        buffer.create_tag ("h3", "scale", 1.1, "weight", Pango.Weight.BOLD);
        buffer.create_tag ("bold", "weight", Pango.Weight.BOLD);
        buffer.create_tag ("italic", "style", Pango.Style.ITALIC);
        buffer.create_tag ("code", "family", "monospace");
        buffer.create_tag ("mark", "foreground-rgba", Gdk.RGBA () { red = 0.5, green = 0.5, blue = 0.5, alpha = 0.9 });
        buffer.create_tag ("done", "strikethrough", true, "foreground-rgba",
            Gdk.RGBA () { red = 0.5, green = 0.5, blue = 0.5, alpha = 0.9 });

        /* A new note has no file yet (and a failed read leaves null). */
        string? text = null;
        try {
            FileUtils.get_contents (note_path, out text);
        } catch (Error e) {}
        buffer.text = text ?? "";
        highlight ();
        update_title ();
        buffer.changed.connect (() => {
            highlight ();
            update_title ();
            if (save_timer != 0)
                Source.remove (save_timer);
            save_timer = Timeout.add (500, () => {
                save_timer = 0;
                save ();
                return Source.REMOVE;
            });
        });

        var scroller = new Gtk.ScrolledWindow (null, null);
        scroller.hscrollbar_policy = Gtk.PolicyType.NEVER;
        scroller.add (view);
        add (scroller);

        key_press_event.connect (on_key);
        destroy.connect (() => {
            save ();
            windows.remove (this);
        });
        view.grab_focus ();
        Gtk.TextIter end;
        buffer.get_end_iter (out end);
        buffer.place_cursor (end);
    }

    private bool on_key (Gdk.EventKey e) {
        var mods = e.state & Gtk.accelerator_get_default_mod_mask ();
        if (e.keyval == Gdk.Key.Escape && mods == 0) {
            destroy ();
            return true;
        }
        if (mods == Gdk.ModifierType.CONTROL_MASK) {
            switch (Gdk.keyval_to_lower (e.keyval)) {
            case Gdk.Key.w:
                destroy ();
                return true;
            case Gdk.Key.n:
                show_note (application, null);
                return true;
            }
        }
        /* Enter on a list line continues the list. */
        if ((e.keyval == Gdk.Key.Return || e.keyval == Gdk.Key.KP_Enter) && mods == 0)
            return continue_list ();
        return false;
    }

    private bool continue_list () {
        var buffer = view.buffer;
        Gtk.TextIter cursor, start;
        buffer.get_iter_at_mark (out cursor, buffer.get_insert ());
        start = cursor;
        start.set_line_offset (0);
        var line = buffer.get_text (start, cursor, false);
        MatchInfo m;
        if (!/^(\s*)([-*+] \[[ xX]\] |[-*+] |(\d+)\. )/.match (line, 0, out m))
            return false;
        var marker = m.fetch (0);
        /* Enter on an empty item ends the list. */
        if (line == marker) {
            buffer.delete (ref start, ref cursor);
            return true;
        }
        var number = m.fetch (3);
        if (number != null && number != "")
            marker = m.fetch (1) + "%d. ".printf (int.parse (number) + 1);
        else if ("[" in marker)
            marker = marker.replace ("[x]", "[ ]").replace ("[X]", "[ ]");
        buffer.insert_at_cursor ("\n" + marker, -1);
        view.scroll_mark_onscreen (buffer.get_insert ());
        return true;
    }

    private void update_title () {
        header.title = Note.title_of (view.buffer.text);
        title = header.title;
    }

    private void save () {
        if (note_path == "")
            return;
        NoteStore.get_default ().save (note_path, view.buffer.text);
    }

    private void delete_note () {
        FileUtils.unlink (note_path);
        note_path = "";
        destroy ();
    }

    /* Restyle the whole note: they're short. */
    private void highlight () {
        if (highlighting)
            return;
        highlighting = true;
        var buffer = view.buffer;
        Gtk.TextIter start, end;
        buffer.get_bounds (out start, out end);
        buffer.remove_all_tags (start, end);
        var lines = buffer.text.split ("\n");
        for (int n = 0; n < lines.length; n++) {
            var line = lines[n];
            if (line.has_prefix ("# ")) {
                tag_line (n, "h1");
                tag_chars (n, 0, 2, "mark");
            } else if (line.has_prefix ("## ")) {
                tag_line (n, "h2");
                tag_chars (n, 0, 3, "mark");
            } else if (line.has_prefix ("### ")) {
                tag_line (n, "h3");
                tag_chars (n, 0, 4, "mark");
            }
            MatchInfo m;
            if (/^\s*([-*+] \[[ xX]\]|[-*+]|\d+\.) /.match (line, 0, out m)) {
                int s, e;
                m.fetch_pos (1, out s, out e);
                tag_bytes (n, line, s, e, "mark");
                if ("[x]" in m.fetch (1).down ())
                    tag_bytes (n, line, e, line.length, "done");
            }
            tag_pattern (n, line, /\*\*[^*]+\*\*/, "bold", 2);
            tag_pattern (n, line, /(?<![*\w])\*[^*\s][^*]*\*(?!\*)|(?<!\w)_[^_\s][^_]*_(?!\w)/, "italic", 1);
            tag_pattern (n, line, /`[^`]+`/, "code", 1);
        }
        highlighting = false;
    }

    /* marker: length of the ** or ` around the match, shown dimmed. */
    private void tag_pattern (int n, string line, Regex re, string tag, int marker) {
        MatchInfo m;
        if (!re.match (line, 0, out m))
            return;
        try {
            do {
                int s, e;
                m.fetch_pos (0, out s, out e);
                tag_bytes (n, line, s, e, tag);
                tag_bytes (n, line, s, s + marker, "mark");
                tag_bytes (n, line, e - marker, e, "mark");
            } while (m.next ());
        } catch (RegexError err) {}
    }

    private void tag_line (int n, string tag) {
        Gtk.TextIter start, end;
        view.buffer.get_iter_at_line (out start, n);
        end = start;
        end.forward_to_line_end ();
        view.buffer.apply_tag_by_name (tag, start, end);
    }

    /* Byte offsets in the line (from Regex) to buffer positions. */
    private void tag_bytes (int n, string line, int s, int e, string tag) {
        tag_chars (n, line.substring (0, s).char_count (), line.substring (0, e).char_count (), tag);
    }

    private void tag_chars (int n, int s, int e, string tag) {
        Gtk.TextIter start, end;
        view.buffer.get_iter_at_line_offset (out start, n, s);
        view.buffer.get_iter_at_line_offset (out end, n, e);
        view.buffer.apply_tag_by_name (tag, start, end);
    }
}

public class NotesProvider : Object, Provider {
    private NoteStore store;
    private Gtk.Application app;

    public NotesProvider (Gtk.Application app) {
        this.app = app;
        store = NoteStore.get_default ();
    }

    public void reload () {
        store.reload ();
    }

    public string scope_title () {
        return "Notes";
    }

    public string scope_placeholder () {
        return "Search notes…";
    }

    public bool detail_view () {
        return true;
    }

    public void search (string query, GenericArray<Item> results) {
        add_command (results, create_item (), query, { "new note", "write", "jot" });
        add_command (results, search_item (), query, { "notes" });
        var q = query.casefold ();
        for (int i = 0; i < store.notes.length; i++) {
            var note = store.notes[i];
            var score = Fuzzy.score_folded (q, note.title ().casefold ());
            if (score > 0) {
                var item = note_item (note);
                item.score = score;
                results.add (item);
            }
        }
    }

    private static void add_command (GenericArray<Item> results, Item item, string query, string[] keywords) {
        var score = Fuzzy.score (query, item.title);
        foreach (var word in keywords)
            score = double.max (score, 0.8 * Fuzzy.score (query, word));
        if (score > 0) {
            item.score = score;
            results.add (item);
        }
    }

    public Item? lookup (string id) {
        if (id == "command:note-create")
            return create_item ();
        if (id == "command:notes")
            return search_item ();
        if (id.has_prefix ("note:")) {
            var note = store.find (id);
            return note != null ? note_item (note) : null;
        }
        return null;
    }

    private Item create_item () {
        var item = new Item ("command:note-create", "Create Note");
        item.icon = new ThemedIcon.from_names ({ "document-new", "accessories-text-editor" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (new ItemAction ("Create Note", () => NoteWindow.show_note (app, null)));
        return item;
    }

    private Item search_item () {
        var item = new Item ("command:notes", "Search Notes");
        item.icon = new ThemedIcon.from_names ({ "accessories-text-editor", "text-editor" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (ItemAction.opening ("Search Notes", this));
        return item;
    }

    public void browse_scope (GenericArray<Item> results) {
        search_scope ("", results);
    }

    /* In the scope, the whole text counts, newest first. */
    public void search_scope (string query, GenericArray<Item> results) {
        var words = query.casefold ().split_set (" \t");
        for (int i = 0; i < store.notes.length; i++) {
            var note = store.notes[i];
            var folded = note.text.casefold ();
            var match = true;
            foreach (var w in words)
                if (w != "" && !(w in folded))
                    match = false;
            if (!match)
                continue;
            var item = note_item (note);
            item.section = date_section (note.mtime);
            results.add (item);
        }
        if (query == "" && results.length == 0)
            results.add (create_item ());
    }

    private Item note_item (Note note) {
        var item = new Item (note.id (), note.title ());
        item.icon = new ThemedIcon.from_names ({ "text-x-generic-symbolic", "text-x-generic" });
        item.accessory = "Note";
        item.section = "Notes";
        item.customizable = true;
        item.detail = () => detail (note);
        var path = note.path;
        var text = note.text;
        item.add (new ItemAction ("Open Note", () => NoteWindow.show_note (app, path)));
        item.add (new ItemAction ("Copy Note Text", () => copy_text (text)));
        item.add (new ItemAction ("Create Note", () => NoteWindow.show_note (app, null))
            .with_shortcut (Gdk.Key.n, Gdk.ModifierType.CONTROL_MASK));
        item.add (new ItemAction ("Delete Note", () => store.remove (note))
            .staying_open ().confirmed ()
            .with_shortcut (Gdk.Key.x, Gdk.ModifierType.CONTROL_MASK));
        return item;
    }

    private Gtk.Widget detail (Note note) {
        var d = new DetailView ();
        d.set_text (note.text, false);
        d.add_row ("Characters", note.text.char_count ().to_string ());
        int words = 0;
        foreach (var w in note.text.split_set (" \t\n"))
            if (w != "")
                words++;
        d.add_row ("Words", words.to_string ());
        d.add_row ("Modified", friendly_time (note.mtime));
        d.show_all ();
        return d;
    }
}

}
