/* Emoji & Symbols. Emoji come from GTK's own data (the emoji chooser's
 * /org/gtk/libgtk/emoji/<lang>.data, already in memory), symbols from
 * data/symbols.tsv (made by gen-symbols.py in xfce-component-gallery/launcher/tools).
 *
 * Root search has a "Search Emoji & Symbols" command that opens this as a
 * grid; ":name" in root search lists matching emoji directly. */
namespace KoiLauncher {

public class EmojiProvider : Object, Provider {
    private class Glyph {
        public string text;
        public string name;
        public string keywords;
        public string kind;   /* "Emoji" or a symbol block */
        /* casefold()ed once, for matching */
        public string folded_name;
        public string folded_keywords;
    }

    private GenericArray<Glyph>? glyphs;
    private HashTable<string, Glyph> by_text = new HashTable<string, Glyph> (str_hash, str_equal);
    private History history;
    private bool paste_works = can_paste ();

    public EmojiProvider (History history) {
        this.history = history;
    }

    public string scope_title () {
        return "Emoji & Symbols";
    }

    public string scope_placeholder () {
        return "Search emoji and symbols…";
    }

    public bool grid () {
        return true;
    }

    public string? history_prefix () {
        return "emoji:";
    }

    /* Loaded on first use: a few thousand entries. */
    private void load () {
        if (glyphs != null)
            return;
        glyphs = new GenericArray<Glyph> ();
        load_gtk_emoji ();
        load_symbols ();
    }

    private void load_gtk_emoji () {
        Bytes? bytes = null;
        var languages = Intl.get_language_names ();
        foreach (var lang in languages) {
            try {
                bytes = resources_lookup_data ("/org/gtk/libgtk/emoji/%s.data".printf (lang),
                    ResourceLookupFlags.NONE);
                break;
            } catch (Error e) {}
        }
        if (bytes == null) {
            try {
                bytes = resources_lookup_data ("/org/gtk/libgtk/emoji/en.data", ResourceLookupFlags.NONE);
            } catch (Error e) {
                warning ("no emoji data in GTK: %s", e.message);
                return;
            }
        }
        /* a(auss): code points, name, keyword. A 0 code point marks
         * where a skin tone could go. */
        var data = new Variant.from_bytes (new VariantType ("a(auss)"), bytes, true);
        var iter = data.iterator ();
        Variant? entry;
        while ((entry = iter.next_value ()) != null) {
            var points = entry.get_child_value (0);
            var text = new StringBuilder ();
            for (size_t i = 0; i < points.n_children (); i++) {
                var c = points.get_child_value (i).get_uint32 ();
                if (c != 0)
                    text.append_unichar ((unichar) c);
            }
            var g = new Glyph ();
            g.text = text.str;
            g.name = entry.get_child_value (1).get_string ();
            g.keywords = entry.get_child_value (2).get_string ();
            g.kind = "Emoji";
            add (g);
        }
    }

    private void load_symbols () {
        try {
            var bytes = resources_lookup_data ("/org/koi/launcher/symbols.tsv", ResourceLookupFlags.NONE);
            foreach (var line in ((string) bytes.get_data ()).split ("\n")) {
                if (line == "" || line.has_prefix ("#"))
                    continue;
                var parts = line.split ("\t");
                if (parts.length < 3 || by_text.contains (parts[0]))
                    continue;
                var g = new Glyph ();
                g.text = parts[0];
                g.name = parts[1];
                g.keywords = "";
                g.kind = parts[2];
                add (g);
            }
        } catch (Error e) {
            warning ("symbols: %s", e.message);
        }
    }

    private void add (Glyph g) {
        g.folded_name = g.name.casefold ();
        g.folded_keywords = g.keywords.casefold ();
        glyphs.add (g);
        by_text[g.text] = g;
    }

    /* ---- Provider ---- */

    /* Inside the scope: everything matching. In root search: the command,
     * and emoji only after ":". */
    public void search (string query, GenericArray<Item> results) {
        if (query.has_prefix (":")) {
            var q = query.substring (1).strip ();
            if (q == "")
                return;
            var matches = new GenericArray<Item> ();
            match (q, matches);
            for (int i = 0; i < matches.length && i < 8; i++) {
                matches[i].group = Group.TOP;
                matches[i].section = "Emoji & Symbols";
                results.add (matches[i]);
            }
            return;
        }
        var s = Fuzzy.score (query, "Search Emoji & Symbols");
        foreach (var keyword in new string[] { "emoji", "symbols", "unicode", "characters" })
            s = double.max (s, 0.85 * Fuzzy.score (query, keyword));
        if (s > 0) {
            var item = command_item ();
            item.score = s;
            results.add (item);
        }
    }

    public void search_scope (string query, GenericArray<Item> results) {
        match (query, results);
    }

    private void match (string query, GenericArray<Item> results) {
        load ();
        var q = query.casefold ();
        for (int i = 0; i < glyphs.length; i++) {
            var g = glyphs[i];
            var s = Fuzzy.score_folded (q, g.folded_name);
            if (g.folded_keywords != "")
                s = double.max (s, 0.9 * Fuzzy.score_folded (q, g.folded_keywords));
            /* Subsequence matches are noise among thousands of names. */
            if (s >= 0.6) {
                var item = make_item (g);
                item.score = s + 0.1 * history.boost (item.id);
                results.add (item);
            }
        }
        results.sort ((a, b) => a.score > b.score ? -1 : (a.score < b.score ? 1 : 0));
        if (results.length > 400)
            results.remove_range (400, results.length - 400);
    }

    public void browse (GenericArray<Item> results) {
        results.add (command_item ());
    }

    /* The scope with an empty query: recent ones, then every emoji
     * (symbols are found by searching). */
    public void browse_scope (GenericArray<Item> results) {
        load ();
        var seen = new HashTable<string, bool> (str_hash, str_equal);
        foreach (var id in history.recent (24, "emoji:", null)) {
            var g = by_text[id.substring (6)];
            if (g != null) {
                var item = make_item (g);
                item.section = "Recent";
                results.add (item);
                seen[g.text] = true;
            }
        }
        for (int i = 0; i < glyphs.length; i++)
            if (glyphs[i].kind == "Emoji" && !seen.contains (glyphs[i].text))
                results.add (make_item (glyphs[i]));
    }

    public Item? lookup (string id) {
        if (id == "command:emoji")
            return command_item ();
        return null;
    }

    private Item command_item () {
        var item = new Item ("command:emoji", "Search Emoji & Symbols");
        item.icon = new ThemedIcon.from_names ({ "face-smile", "face-smile-symbolic", "emoji-people-symbolic" });
        item.accessory = "Command";
        item.section = "Commands";
        item.add (ItemAction.opening ("Search Emoji & Symbols", this));
        return item;
    }

    private Item make_item (Glyph g) {
        var name = g.name.substring (0, 1).up () + g.name.substring (1);
        var item = new Item ("emoji:" + g.text, name);
        item.glyph = g.text;
        item.subtitle = g.keywords != "" ? g.keywords : null;
        item.accessory = g.kind;
        item.section = g.kind;
        item.customizable = false;
        var text = g.text;
        item.add (new ItemAction ("Copy to Clipboard", () => copy_text (text)));
        if (paste_works)
            item.add (new ItemAction ("Paste to Active App", () => {
                copy_text (text);
                paste_soon ();
            }));
        item.add (new ItemAction ("Copy Name", () => copy_text (name)));
        item.add (new ItemAction ("Copy Code Point", () => copy_text (code_points (text))));
        return item;
    }

    private static string code_points (string text) {
        string[] parts = {};
        int i = 0;
        unichar c;
        while (text.get_next_char (ref i, out c))
            parts += "U+%04X".printf ((uint) c);
        return string.joinv (" ", parts);
    }
}

}
