/* What providers return: one result row and the things it can do. */
namespace KoiLauncher {

/* Results are sorted by group first, then by score. */
public enum Group {
    TOP,       /* calculator answers, links: the query *is* the result */
    NORMAL,    /* apps, commands: ranked together under "Results" */
    FALLBACK   /* web searches: always last */
}

public delegate void ActionFunc () throws Error;

/* Builds the preview pane for a selected item (clipboard, files, notes). */
public delegate Gtk.Widget DetailFunc ();

/* One entry of the actions panel (Ctrl+K). The first action runs on
 * Enter, the second on Ctrl+Enter, others on their own shortcut. */
public class ItemAction : Object {
    public string title;
    /* Ask for a second Enter first (log out, shut down, ...). */
    public bool confirm;
    /* Instead of running and hiding, the window: */
    public Provider? opens;       /* searches only this provider */
    public string? complete;      /* puts this text in the search field; if
                                   * it's already there, runs instead */
    public Form? form;            /* shows this form */
    /* Run, then stay open and refresh (delete, edit). */
    public bool keep_open;
    public uint key;
    public Gdk.ModifierType mods;
    private ActionFunc func;

    public ItemAction (string title, owned ActionFunc func) {
        this.title = title;
        this.func = (owned) func;
    }

    public ItemAction with_shortcut (uint key, Gdk.ModifierType mods) {
        this.key = key;
        this.mods = mods;
        return this;
    }

    public ItemAction confirmed () {
        confirm = true;
        return this;
    }

    public ItemAction staying_open () {
        keep_open = true;
        return this;
    }

    public static ItemAction opening (string title, Provider scope) {
        var a = new ItemAction (title, () => {});
        a.opens = scope;
        return a;
    }

    /* then: what Enter does once the text is in place and nothing more
     * was typed. */
    public static ItemAction completing (string title, string text, owned ActionFunc then) {
        var a = new ItemAction (title, (owned) then);
        a.complete = text;
        return a;
    }

    public static ItemAction showing (string title, Form form) {
        var a = new ItemAction (title, () => {});
        a.form = form;
        return a;
    }

    public void run () throws Error {
        func ();
    }
}

public class Item : Object {
    /* Stable id for history ("app:firefox-esr.desktop"). */
    public string id;
    public string title;
    public string? subtitle;
    public Icon? icon;
    /* Dim text at the right edge ("Application", "Command"). */
    public string? accessory;
    /* Header when browsing (empty query), or for TOP/FALLBACK groups. */
    public string section = "";
    public Group group = Group.NORMAL;
    /* Extra CSS class for the row ("calculator"). */
    public string? style;
    /* Text drawn instead of the icon (emoji, symbols). */
    public string? glyph;
    /* Offer "Set Alias…" and "Set Hotkey…" (needs lookup() to work). */
    public bool customizable = true;
    /* Preview shown beside the list in scopes with detail_view (). */
    public DetailFunc? detail;
    public double score;
    /* Count uses for ranking and the "Recent" section. */
    public bool remember = true;
    public GenericArray<ItemAction> actions = new GenericArray<ItemAction> ();

    public Item (string id, string title) {
        this.id = id;
        this.title = title;
    }

    public ItemAction add (ItemAction action) {
        actions.add (action);
        return action;
    }
}

/* A source of results ("extension" in Raycast's terms). */
public interface Provider : Object {
    /* Add results matching a non-empty query. */
    public abstract void search (string query, GenericArray<Item> results);

    /* Items shown with an empty query. */
    public virtual void browse (GenericArray<Item> results) {}

    /* Rebuild an item from its id (for "Recent", aliases and hotkeys),
     * or null if not ours. */
    public virtual Item? lookup (string id) {
        return null;
    }

    /* Called each time the window opens: reread files that may have changed. */
    public virtual void reload () {}

    /* When opened as a scope (ItemAction.opens): */
    public virtual string scope_title () {
        return "";
    }

    public virtual string scope_placeholder () {
        return "Search…";
    }

    /* Search and browse while opened as a scope; by default the same as
     * in root search. */
    public virtual void search_scope (string query, GenericArray<Item> results) {
        search (query, results);
    }

    public virtual void browse_scope (GenericArray<Item> results) {
        browse (results);
    }

    /* Show a preview pane (Item.detail) beside the list. */
    public virtual bool detail_view () {
        return false;
    }

    /* A type filter in the search bar ("All Types", "Text Only", ...);
     * set_filter () gets the chosen index. */
    public virtual string[] filters () {
        return {};
    }

    public virtual void set_filter (int index) {}

    /* Show results as a grid of glyphs instead of a list. */
    public virtual bool grid () {
        return false;
    }

    /* Ids this provider's recent items start with, for its own "Recent";
     * root search leaves them out. */
    public virtual string? history_prefix () {
        return null;
    }
}

}
