/* The palette: a search field, results grouped under headers, a footer
 * with the Enter action, and an actions panel (Ctrl+K) floating over the
 * results. Focus stays in the search field (except in forms): the window
 * handles the navigation keys itself.
 *
 *   window.koi-launcher[.composited]
 *     box.launcher
 *       box.query-box: image.search-icon, label.scope-pill, overlay (entry.query, label.query-placeholder),
 *                      combobox.filter (scopes with filters)
 *       overlay
 *         stack
 *           "list": box: scrolledwindow > list.results > row.result[.confirm]
 *                        box.detail-pane > DetailView (scopes with a preview)
 *           "grid": scrolledwindow > viewport > GlyphGrid (drawingarea.glyphs)
 *           "form": box.form: grid (label.field-label, entry), label.form-error
 *                   (the form's title is in the scope pill)
 *         revealer > box.actions-panel > label.section, list.actions
 *       box.footer: label.status, .hint (label + label.key ...)
 *
 * A scope (ItemAction.opens) searches a single provider, shown as a pill
 * in the search field; Backspace on an empty query or Esc leaves it.
 *
 * On Wayland it's a layer-shell overlay with exclusive keyboard; on X11 an
 * undecorated window that hides when it loses focus. */
namespace KoiLauncher {

const int WIDTH = 720;
const int LIST_HEIGHT = 400;
const int PAGE = 8;
const int DETAIL_LIST_WIDTH = 290;
/* Rows are made this many at a time, more as the list scrolls: a scope
 * like Clipboard History can have hundreds of results. */
const int ROW_BATCH = 30;
const int FIRST_ROWS = 16;   /* a screenful and a bit */

class ResultRow : Gtk.ListBoxRow {
    public Item item;
    public string header;

    public ResultRow (Item item, string header, Config config, bool compact) {
        this.item = item;
        this.header = header;
        can_focus = false;
        get_style_context ().add_class ("result");
        if (item.style != null)
            get_style_context ().add_class (item.style);

        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 12);
        if (item.glyph != null) {
            var glyph = new Gtk.Label (item.glyph);
            glyph.width_chars = 2;
            glyph.get_style_context ().add_class ("glyph-icon");
            box.pack_start (glyph, false, false, 0);
        } else {
            var image = new Gtk.Image ();
            if (item.icon != null)
                image.gicon = item.icon;
            else
                image.icon_name = "application-x-executable";
            image.pixel_size = compact ? 20 : 24;
            box.pack_start (image, false, false, 0);
        }

        var title = label (item.title, "title");
        var has_subtitle = item.subtitle != null && item.subtitle != "";
        box.pack_start (title, !has_subtitle, !has_subtitle, 0);
        if (has_subtitle) {
            var subtitle = label (item.subtitle, "subtitle");
            /* Beside a preview pane: shortened from the left (a file's folder). */
            if (compact)
                subtitle.ellipsize = Pango.EllipsizeMode.START;
            box.pack_start (subtitle, true, true, 0);
        }
        /* Beside a preview pane there's only room for the title and subtitle. */
        if (compact) {
            add (box);
            return;
        }
        if (item.accessory != null)
            box.pack_end (label (item.accessory, "accessory"), false, false, 0);
        if (item.customizable) {
            var hotkey = config.hotkey_of (item.id);
            if (hotkey != null)
                box.pack_end (keys (Config.label_of (hotkey).split ("+")), false, false, 0);
            var alias = config.alias_of (item.id);
            if (alias != null) {
                var tag = new Gtk.Label (alias);
                tag.get_style_context ().add_class ("alias");
                box.pack_end (tag, false, false, 0);
            }
        }
        add (box);
    }

    private static Gtk.Label label (string text, string style) {
        var l = new Gtk.Label (text);
        l.xalign = 0;
        l.ellipsize = Pango.EllipsizeMode.END;
        l.single_line_mode = true;
        l.get_style_context ().add_class (style);
        return l;
    }
}

/* Beside a preview pane the list keeps one width: a Box would otherwise
 * give it more or less room depending on what the rows contain. */
class ListScroller : Gtk.ScrolledWindow {
    public int fixed_width = -1;

    public ListScroller () {
        Object (hadjustment: null, vadjustment: null);
    }

    public override void get_preferred_width (out int minimum, out int natural) {
        base.get_preferred_width (out minimum, out natural);
        if (fixed_width > 0)
            minimum = natural = fixed_width;
    }

    public override void get_preferred_width_for_height (int height, out int minimum, out int natural) {
        base.get_preferred_width_for_height (height, out minimum, out natural);
        if (fixed_width > 0)
            minimum = natural = fixed_width;
    }
}

class ActionRow : Gtk.ListBoxRow {
    public ItemAction action;

    public ActionRow (ItemAction action, int index) {
        this.action = action;
        can_focus = false;
        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 12);
        var title = new Gtk.Label (action.title);
        title.xalign = 0;
        title.ellipsize = Pango.EllipsizeMode.END;
        box.pack_start (title, true, true, 0);
        box.pack_end (keys (shortcut_keys (action, index)), false, false, 0);
        add (box);
    }
}

/* Key caps for an action: Enter, Ctrl+Enter, or its own shortcut. */
string[] shortcut_keys (ItemAction action, int index) {
    if (index == 0)
        return { "↵" };
    if (index == 1)
        return { "Ctrl", "↵" };
    if (action.key == 0)
        return {};
    string[] caps = {};
    if (Gdk.ModifierType.CONTROL_MASK in action.mods)
        caps += "Ctrl";
    if (Gdk.ModifierType.SHIFT_MASK in action.mods)
        caps += "Shift";
    if (Gdk.ModifierType.MOD1_MASK in action.mods)
        caps += "Alt";
    caps += Gdk.keyval_name (Gdk.keyval_to_upper (action.key));
    return caps;
}

Gtk.Box keys (string[] caps) {
    var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 3);
    foreach (var cap in caps) {
        var l = new Gtk.Label (cap);
        l.get_style_context ().add_class ("key");
        box.pack_start (l, false, false, 0);
    }
    return box;
}

public class LauncherWindow : Gtk.Window {
    private const string PLACEHOLDER = "Search for apps and commands…";

    private Gtk.Box frame;
    private Gtk.Box query_box;
    private Gtk.Overlay query_overlay;
    private Gtk.Entry entry;
    private Gtk.Label placeholder_label;
    private Gtk.Label scope_pill;
    private Gtk.Stack stack;
    private Gtk.ListBox list;
    private Gtk.Label list_placeholder;
    private ListScroller scroller;
    private Gtk.Box detail_pane;
    private Gtk.Separator detail_separator;
    private Gtk.ComboBoxText filter_combo;
    private bool filling_filters;
    /* The current results; rows exist for the first shown_rows. */
    private GenericArray<Item> results = new GenericArray<Item> ();
    private int shown_rows;
    private string results_query = "";
    private uint refresh_source;
    private uint detail_source;
    private bool grid_filled;
    private GlyphGrid glyph_grid;
    private Gtk.ScrolledWindow grid_scroller;
    private Gtk.Box form_page;
    private Gtk.Revealer actions_revealer;
    private Gtk.Label actions_title;
    private Gtk.ListBox actions_list;
    private Gtk.Label status;
    private Gtk.Button clipboard_button;
    private ClipboardProvider clipboard_provider;
    private Gtk.Label primary_title;
    private Gtk.Box primary_hint;
    private Gtk.Box actions_hint;
    private Gtk.Separator actions_separator;

    private GenericArray<Provider> providers = new GenericArray<Provider> ();
    private History history = new History ();
    private Config config = Config.get_default ();
    /* Waiting for a second Enter. */
    private ItemAction? confirming;
    /* Searching only this provider. */
    private Provider? scope;
    private Form? form;
    private GenericArray<Gtk.Entry> form_entries = new GenericArray<Gtk.Entry> ();
    private Gtk.Label form_error;
    private bool layer_shell;

    public LauncherWindow (Gtk.Application app) {
        Object (application: app, type: Gtk.WindowType.TOPLEVEL);
        title = "Launcher";
        decorated = false;
        resizable = false;
        skip_taskbar_hint = true;
        skip_pager_hint = true;
        type_hint = Gdk.WindowTypeHint.DIALOG;
        set_keep_above (true);
        get_style_context ().add_class ("koi-launcher");

        layer_shell = GtkLayerShell.is_supported ();
        if (layer_shell) {
            GtkLayerShell.init_for_window (this);
            GtkLayerShell.set_namespace (this, "koi-launcher");
            GtkLayerShell.set_layer (this, GtkLayerShell.Layer.OVERLAY);
            GtkLayerShell.set_keyboard_mode (this, GtkLayerShell.KeyboardMode.EXCLUSIVE);
            GtkLayerShell.set_anchor (this, GtkLayerShell.Edge.TOP, true);
        }

        /* Order matters only for browsing: sections follow it. */
        providers.add (new CalculatorProvider ());
        providers.add (new ShellProvider ());
        providers.add (new WebProvider ());
        providers.add (new SystemProvider ());
        providers.add (new EmojiProvider (history));
        providers.add (new QuicklinksProvider ());
        clipboard_provider = new ClipboardProvider ();
        providers.add (clipboard_provider);
        providers.add (new FilesProvider ());
        providers.add (new NotesProvider (app));
        providers.add (new AppsProvider ());

        build ();

        /* Transparent around the rounded frame, if something composites;
         * picked again when a compositor starts or stops. */
        update_look ();
        realize.connect (mark_effects);
        /* A new theme can bring a new radius: tell the compositor. */
        frame.style_updated.connect (() => {
            if (get_realized ())
                mark_effects ();
        });
        get_screen ().composited_changed.connect (() => {
            /* koi-compositor's picom may write its pid a moment after it
             * takes the screen. */
            Timeout.add (500, () => {
                restyle ();
                return Source.REMOVE;
            });
        });

        add_events (Gdk.EventMask.BUTTON_PRESS_MASK);
        key_press_event.connect (on_key);
        button_press_event.connect (on_button);
        focus_out_event.connect (() => {
            if (!layer_shell)
                hide_launcher ();
            return false;
        });
        delete_event.connect (() => {
            hide_launcher ();
            return true;
        });
    }

    private void build () {
        frame = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        frame.get_style_context ().add_class ("launcher");
        frame.set_size_request (WIDTH, -1);

        /* GTK 3 hides an entry's placeholder while it has focus, and this
         * one always has: draw it as a label on top instead. */
        query_box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
        query_box.get_style_context ().add_class ("query-box");
        var search_icon = new Gtk.Image.from_icon_name ("system-search-symbolic", Gtk.IconSize.MENU);
        search_icon.get_style_context ().add_class ("search-icon");
        query_box.pack_start (search_icon, false, false, 0);
        scope_pill = new Gtk.Label ("");
        scope_pill.valign = Gtk.Align.CENTER;
        scope_pill.get_style_context ().add_class ("scope-pill");
        scope_pill.no_show_all = true;
        query_box.pack_start (scope_pill, false, false, 0);
        entry = new Gtk.Entry ();
        entry.get_style_context ().add_class ("query");
        placeholder_label = new Gtk.Label (PLACEHOLDER);
        placeholder_label.halign = Gtk.Align.START;
        placeholder_label.get_style_context ().add_class ("query-placeholder");
        query_overlay = new Gtk.Overlay ();
        query_overlay.add (entry);
        query_overlay.add_overlay (placeholder_label);
        query_overlay.set_overlay_pass_through (placeholder_label, true);
        query_box.pack_start (query_overlay, true, true, 0);
        filter_combo = new Gtk.ComboBoxText ();
        filter_combo.valign = Gtk.Align.CENTER;
        filter_combo.focus_on_click = false;
        filter_combo.can_focus = false;
        filter_combo.tooltip_text = "Filter (Ctrl+F)";
        filter_combo.get_style_context ().add_class ("filter");
        filter_combo.no_show_all = true;
        filter_combo.changed.connect (() => {
            if (filling_filters || scope == null || filter_combo.active < 0)
                return;
            scope.set_filter (filter_combo.active);
            refresh ();
            entry.grab_focus_without_selecting ();
        });
        query_box.pack_end (filter_combo, false, false, 0);
        entry.changed.connect (() => {
            placeholder_label.visible = entry.text == "";
            refresh_soon ();
        });
        frame.pack_start (query_box, false, false, 0);
        frame.pack_start (new Gtk.Separator (Gtk.Orientation.HORIZONTAL), false, false, 0);

        stack = new Gtk.Stack ();
        stack.set_size_request (-1, LIST_HEIGHT);
        stack.add_named (build_list (), "list");
        stack.add_named (build_grid (), "grid");
        form_page = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        form_page.get_style_context ().add_class ("form");
        stack.add_named (form_page, "form");

        var overlay = new Gtk.Overlay ();
        overlay.add (stack);
        overlay.add_overlay (build_actions_panel ());
        frame.pack_start (overlay, true, true, 0);
        frame.pack_start (build_footer (), false, false, 0);

        add (frame);
        frame.show_all ();
        actions_revealer.reveal_child = false;
    }

    private Gtk.Widget build_list () {
        list = new Gtk.ListBox ();
        list.get_style_context ().add_class ("results");
        list.can_focus = false;
        list.selection_mode = Gtk.SelectionMode.BROWSE;
        list.activate_on_single_click = true;
        list.set_header_func (update_header);
        list.row_activated.connect ((row) => run_index (((ResultRow) row).item, 0));
        list.row_selected.connect (() => {
            confirming = null;
            update_footer ();
            update_detail ();
        });
        list_placeholder = new Gtk.Label ("No results");
        list_placeholder.justify = Gtk.Justification.CENTER;
        list_placeholder.get_style_context ().add_class ("placeholder");
        list_placeholder.show ();
        list.set_placeholder (list_placeholder);

        scroller = new ListScroller ();
        scroller.hscrollbar_policy = Gtk.PolicyType.NEVER;
        scroller.add (list);
        /* Near the end: make the next rows. */
        scroller.vadjustment.value_changed.connect (() => {
            var adj = scroller.vadjustment;
            if (shown_rows < results.length && adj.value + adj.page_size > adj.upper - 200)
                show_rows (shown_rows + ROW_BATCH);
        });

        var page = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
        page.pack_start (scroller, true, true, 0);
        detail_separator = new Gtk.Separator (Gtk.Orientation.VERTICAL);
        detail_separator.no_show_all = true;
        page.pack_start (detail_separator, false, false, 0);
        detail_pane = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        detail_pane.get_style_context ().add_class ("detail-pane");
        detail_pane.no_show_all = true;
        page.pack_start (detail_pane, true, true, 0);
        return page;
    }

    /* Scopes with previews: a narrow list and the selected item's preview. */
    private bool detail_mode () {
        return scope != null && scope.detail_view () && form == null;
    }

    /* After the list has redrawn, and only for the row that stays
     * selected: holding ↓ through files doesn't load every image. */
    private void update_detail () {
        if (detail_source != 0)
            Source.remove (detail_source);
        detail_source = Idle.add (() => {
            detail_source = 0;
            build_detail ();
            return Source.REMOVE;
        });
    }

    private void build_detail () {
        detail_pane.foreach ((w) => w.destroy ());
        if (!detail_mode ())
            return;
        var row = list.get_selected_row () as ResultRow;
        if (row != null && row.item.detail != null) {
            var widget = row.item.detail ();
            detail_pane.pack_start (widget, true, true, 0);
            widget.show_all ();
        }
    }

    private Gtk.Widget build_grid () {
        glyph_grid = new GlyphGrid ();
        glyph_grid.activated.connect ((item) => run_index (item, 0));
        glyph_grid.selection_changed.connect (() => {
            confirming = null;
            update_footer ();
        });
        grid_scroller = new Gtk.ScrolledWindow (null, null);
        grid_scroller.hscrollbar_policy = Gtk.PolicyType.NEVER;
        grid_scroller.add (glyph_grid);
        return grid_scroller;
    }

    private Gtk.Widget build_actions_panel () {
        actions_revealer = new Gtk.Revealer ();
        actions_revealer.transition_type = Gtk.RevealerTransitionType.CROSSFADE;
        actions_revealer.transition_duration = 120;
        actions_revealer.halign = Gtk.Align.END;
        actions_revealer.valign = Gtk.Align.END;
        var panel = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        panel.get_style_context ().add_class ("actions-panel");
        actions_title = new Gtk.Label ("");
        actions_title.xalign = 0;
        actions_title.ellipsize = Pango.EllipsizeMode.END;
        actions_title.get_style_context ().add_class ("section");
        panel.pack_start (actions_title, false, false, 0);
        actions_list = new Gtk.ListBox ();
        actions_list.get_style_context ().add_class ("actions");
        actions_list.can_focus = false;
        actions_list.selection_mode = Gtk.SelectionMode.BROWSE;
        actions_list.activate_on_single_click = true;
        actions_list.row_activated.connect ((row) => {
            var item = selected_item ();
            if (item != null)
                run_action (item, ((ActionRow) row).action);
        });
        panel.pack_start (actions_list, false, false, 0);
        actions_revealer.add (panel);
        return actions_revealer;
    }

    private Gtk.Widget build_footer () {
        var footer = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 8);
        footer.get_style_context ().add_class ("footer");
        /* Clipboard History, one click (or Ctrl+Shift+V) away. */
        clipboard_button = new Gtk.Button ();
        clipboard_button.can_focus = false;
        clipboard_button.relief = Gtk.ReliefStyle.NONE;
        clipboard_button.tooltip_text = "Clipboard History (Ctrl+Shift+V)";
        clipboard_button.get_style_context ().add_class ("footer-button");
        var button_box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 6);
        button_box.pack_start (new Gtk.Image.from_icon_name ("edit-paste-symbolic", Gtk.IconSize.MENU), false, false, 0);
        button_box.pack_start (new Gtk.Label ("Clipboard History"), false, false, 0);
        clipboard_button.add (button_box);
        clipboard_button.clicked.connect (open_clipboard);
        clipboard_button.no_show_all = true;
        button_box.show_all ();
        footer.pack_start (clipboard_button, false, false, 0);

        status = new Gtk.Label ("");
        status.xalign = 0;
        status.ellipsize = Pango.EllipsizeMode.END;
        status.get_style_context ().add_class ("status");
        footer.pack_start (status, true, true, 0);

        actions_hint = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 6);
        actions_hint.get_style_context ().add_class ("hint");
        actions_hint.pack_start (new Gtk.Label ("Actions"), false, false, 0);
        actions_hint.pack_start (keys ({ "Ctrl", "K" }), false, false, 0);
        footer.pack_end (actions_hint, false, false, 0);
        actions_separator = new Gtk.Separator (Gtk.Orientation.VERTICAL);
        footer.pack_end (actions_separator, false, false, 0);

        primary_hint = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 6);
        primary_hint.get_style_context ().add_class ("hint");
        primary_title = new Gtk.Label ("");
        primary_hint.pack_start (primary_title, false, false, 0);
        primary_hint.pack_start (keys ({ "↵" }), false, false, 0);
        footer.pack_end (primary_hint, false, false, 0);
        return footer;
    }

    /* ---- look: solid, own shadow or frosted (see launcher.css) ---- */

    private bool composited = false;
    private bool frosted = false;

    private void update_look () {
        var screen = get_screen ();
        var rgba = screen.get_rgba_visual ();
        composited = rgba != null && screen.is_composited ();
        /* Frosted only where koi-compositor's picom honours _KOI_EFFECTS;
         * layer-shell (Wayland) keeps the frame's own shadow. */
        frosted = composited && !layer_shell && koi_compositor_running ();
        set_visual (composited ? rgba : screen.get_system_visual ());
        var ctx = get_style_context ();
        if (composited && !frosted)
            ctx.add_class ("composited");
        else
            ctx.remove_class ("composited");
        if (frosted)
            ctx.add_class ("frosted");
        else
            ctx.remove_class ("frosted");
    }

    private bool look_is_stale () {
        var screen = get_screen ();
        var now_composited = screen.get_rgba_visual () != null && screen.is_composited ();
        var now_frosted = now_composited && !layer_shell && koi_compositor_running ();
        return now_composited != composited || now_frosted != frosted;
    }

    /* A new visual needs a new X window: unrealize while hidden. */
    private void restyle () {
        if (!look_is_stale () || layer_shell)
            return;
        var was_visible = visible;
        if (was_visible)
            hide_launcher ();
        if (get_realized ())
            unrealize ();
        update_look ();
        if (was_visible)
            show_launcher ();
    }

    /* Is picom running from koi-compositor? Its pid file names it. */
    private static bool koi_compositor_running () {
        var path = Path.build_filename (Environment.get_user_runtime_dir (), "koi-compositor.pid");
        try {
            string pid, comm;
            if (!FileUtils.get_contents (path, out pid))
                return false;
            FileUtils.get_contents ("/proc/%s/comm".printf (pid.strip ()), out comm);
            return comm.strip () == "picom";
        } catch (Error e) {
            return false;
        }
    }

    /* Tells the compositor about the frame (X11 only):
     *  frosted: _KOI_EFFECTS = 1 (blur + shadow) and _KOI_CORNER_RADIUS,
     *    the frame's own radius, so picom rounds them to match;
     *  own shadow: _GTK_FRAME_EXTENTS = the margin, so compositors leave
     *    the transparent margin alone (no box shadow or blur around it). */
    private void mark_effects () {
        var win = get_window () as Gdk.X11.Window;
        if (win == null)
            return;
        var ctx = frame.get_style_context ();
        if (frosted) {
            var radius = ctx.get_property ("border-radius", ctx.get_state ());
            set_cardinals (win, "_KOI_EFFECTS", { 1 });
            set_cardinals (win, "_KOI_CORNER_RADIUS", { (ulong) radius.get_int () });
        } else {
            Gdk.property_delete (win, Gdk.Atom.intern ("_KOI_EFFECTS", false));
            Gdk.property_delete (win, Gdk.Atom.intern ("_KOI_CORNER_RADIUS", false));
        }
        if (composited && !frosted) {
            var m = ctx.get_margin (ctx.get_state ());
            set_cardinals (win, "_GTK_FRAME_EXTENTS",
                           { (ulong) m.left, (ulong) m.right, (ulong) m.top, (ulong) m.bottom });
        } else {
            Gdk.property_delete (win, Gdk.Atom.intern ("_GTK_FRAME_EXTENTS", false));
        }
    }

    /* Format-32 properties are C longs on the client side. */
    private static void set_cardinals (Gdk.Window win, string name, ulong[] values) {
        Gdk.property_change (win, Gdk.Atom.intern (name, false), Gdk.Atom.intern ("CARDINAL", false),
                             32, Gdk.PropMode.REPLACE, (uint8[]) values, values.length);
    }

    /* ---- showing ---- */

    public void toggle () {
        if (visible)
            hide_launcher ();
        else
            show_launcher ();
    }

    public void show_launcher () {
        if (look_is_stale ())
            restyle ();
        config.reload ();
        for (int p = 0; p < providers.length; p++)
            providers[p].reload ();
        /* Start fresh, like Raycast after a while: root search, empty query. */
        close_form (false);
        set_scope (null);
        if (entry.text != "")
            entry.text = "";
        else
            refresh ();
        place ();
        show ();
        present ();
        entry.grab_focus ();
    }

    public void hide_launcher () {
        close_actions ();
        confirming = null;
        hide ();
    }

    /* --run <id> (a hotkey): the item's main action, without the window
     * unless the action needs it. */
    public void run_id (string id) {
        var item = lookup (id);
        if (item == null || item.actions.length == 0) {
            warning ("--run: nothing has the id \"%s\"", id);
            return;
        }
        var action = item.actions[0];
        if (action.opens != null || action.complete != null || action.form != null) {
            show_launcher ();
            run_action (item, action);
        } else if (action.confirm) {
            /* Shut down and friends still want their second Enter. */
            show_launcher ();
            entry.text = config.alias_of (id) ?? item.title;
        } else {
            try {
                action.run ();
                if (item.remember)
                    history.used (item.id);
            } catch (Error e) {
                warning ("%s: %s", action.title, e.message);
            }
        }
    }

    /* A fifth of the way down the monitor, centred. */
    private void place () {
        var display = get_display ();
        Gdk.Monitor? monitor = null;
        if (!layer_shell) {
            int x, y;
            display.get_default_seat ().get_pointer ().get_position (null, out x, out y);
            monitor = display.get_monitor_at_point (x, y);
        }
        monitor = monitor ?? display.get_primary_monitor () ?? display.get_monitor (0);
        var area = monitor.workarea;
        Gtk.Requisition size;
        get_preferred_size (null, out size);
        var top = area.height / 5 - (size.height - frame.get_allocated_height ()) / 2;
        if (layer_shell) {
            GtkLayerShell.set_margin (this, GtkLayerShell.Edge.TOP, int.max (0, top));
        } else {
            move (area.x + (area.width - size.width) / 2, area.y + int.max (0, area.height / 5 - 32));
        }
    }

    private void set_scope (Provider? provider) {
        var changed = scope != provider;
        scope = provider;
        scope_pill.label = provider != null ? provider.scope_title () : "";
        scope_pill.visible = provider != null;
        placeholder_label.label = provider != null ? provider.scope_placeholder () : PLACEHOLDER;
        if (changed) {
            /* A fresh scope starts unfiltered. */
            filling_filters = true;
            filter_combo.remove_all ();
            var names = provider != null ? provider.filters () : new string[0];
            foreach (var name in names)
                filter_combo.append_text (name);
            if (names.length > 0) {
                filter_combo.active = 0;
                provider.set_filter (0);
            }
            filter_combo.visible = names.length > 0;
            filling_filters = false;
        }
        var detail = detail_mode ();
        ((Gtk.Box) scroller.parent).child_set (scroller, "expand", !detail);
        scroller.fixed_width = detail ? DETAIL_LIST_WIDTH : -1;
        scroller.queue_resize ();
        detail_separator.visible = detail;
        detail_pane.visible = detail;
    }

    private void open_clipboard () {
        close_actions ();
        enter_scope (clipboard_provider);
        entry.grab_focus_without_selecting ();
    }

    /* Ctrl+F: the next filter (Shift: the previous one). */
    private void cycle_filter (int delta) {
        var n = scope != null ? scope.filters ().length : 0;
        if (n == 0)
            return;
        filter_combo.active = (filter_combo.active + delta + n) % n;
    }

    private void enter_scope (Provider provider) {
        set_scope (provider);
        if (entry.text != "")
            entry.text = "";
        else
            refresh ();
    }

    private void leave_scope () {
        set_scope (null);
        if (entry.text != "")
            entry.text = "";
        else
            refresh ();
    }

    /* ---- results ---- */

    private bool grid_mode () {
        return scope != null && scope.grid ();
    }

    /* Typing: one search after the keys already queued (fast typing, key
     * repeat), still before the next frame is drawn. */
    private void refresh_soon () {
        if (refresh_source != 0)
            return;
        refresh_source = Idle.add (() => {
            refresh_source = 0;
            refresh ();
            return Source.REMOVE;
        }, Priority.HIGH_IDLE);
    }

    /* Before a key acts on the results, they must match the query. */
    private void flush_refresh () {
        if (refresh_source != 0)
            refresh ();
    }

    private void refresh () {
        if (refresh_source != 0) {
            Source.remove (refresh_source);
            refresh_source = 0;
        }
        if (form != null)
            return;
        confirming = null;
        close_actions ();
        var query = entry.text.strip ();
        var items = new GenericArray<Item> ();
        if (scope != null) {
            if (query == "")
                scope.browse_scope (items);
            else
                scope.search_scope (query, items);
        } else if (query == "") {
            browse (items);
        } else {
            search (query, items);
        }

        if (grid_mode ()) {
            glyph_grid.set_items (items);
            grid_filled = true;
            grid_scroller.vadjustment.value = 0;
            stack.visible_child_name = "grid";
        } else {
            /* Don't keep two thousand emoji around after leaving the grid. */
            if (grid_filled) {
                grid_filled = false;
                glyph_grid.set_items (new GenericArray<Item> ());
            }
            list.foreach ((row) => row.destroy ());
            results = items;
            results_query = query;
            shown_rows = 0;
            show_rows (FIRST_ROWS);
            if (query == "" && scope == null)
                list_placeholder.label = "Nothing recent yet\nType to search apps, commands, emoji and more";
            else if (query == "" && scope != null && scope.filters ().length > 0 && filter_combo.active > 0)
                list_placeholder.label = "Nothing here\nCtrl+F changes the filter";
            else if (query == "" && scope != null)
                list_placeholder.label = "Nothing here yet";
            else
                list_placeholder.label = "No results";
            var first = list.get_row_at_index (0);
            if (first != null)
                list.select_row (first);
            else
                update_detail ();
            scroller.vadjustment.value = 0;
            stack.visible_child_name = "list";
        }
        update_footer ();
    }

    private void show_rows (int upto) {
        upto = int.min (upto, results.length);
        var compact = detail_mode ();
        for (; shown_rows < upto; shown_rows++) {
            var item = results[shown_rows];
            string header;
            /* Scopes keep their own sections (dates, kinds) while searching. */
            if (results_query == "" || item.group != Group.NORMAL || scope != null)
                header = item.section;
            else
                header = "Results";
            var row = new ResultRow (item, header, config, compact);
            row.show_all ();
            list.add (row);
        }
    }

    private Item? lookup (string id) {
        for (int p = 0; p < providers.length; p++) {
            var item = providers[p].lookup (id);
            if (item != null)
                return item;
        }
        return null;
    }

    private void search (string query, GenericArray<Item> items) {
        for (int p = 0; p < providers.length; p++)
            providers[p].search (query, items);
        for (int i = 0; i < items.length; i++)
            if (items[i].remember)
                items[i].score += 0.3 * history.boost (items[i].id);

        /* An alias typed exactly puts its item first. */
        Item? aliased = null;
        var alias_id = config.id_for_alias (query);
        if (alias_id != null) {
            for (int i = 0; i < items.length && aliased == null; i++)
                if (items[i].id == alias_id && items[i].group == Group.NORMAL)
                    aliased = items[i];
            if (aliased == null) {
                aliased = lookup (alias_id);
                if (aliased != null)
                    items.add (aliased);
            }
        }

        /* A strong match hides the loose ones ("shut" finds Shut Down,
         * not every app with "shortcuts" in its keywords). */
        double best = 0;
        for (int i = 0; i < items.length; i++)
            if (items[i].group == Group.NORMAL && items[i] != aliased)
                best = double.max (best, items[i].score);
        var cutoff = double.max (0.2, 0.4 * best);
        for (int i = items.length - 1; i >= 0; i--)
            if (items[i].group == Group.NORMAL && items[i] != aliased && items[i].score < cutoff)
                items.remove_index (i);
        if (aliased != null)
            aliased.score = 100;

        items.sort ((a, b) => {
            if (a.group != b.group)
                return (int) a.group - (int) b.group;
            if (a.score != b.score)
                return a.score > b.score ? -1 : 1;
            return a.title.collate (b.title);
        });
    }

    /* The empty search: only what was used recently, like Raycast's root
     * view. Everything else is a search away. */
    private void browse (GenericArray<Item> items) {
        /* Providers with their own recents (emoji) keep them to themselves. */
        string? skip = null;
        for (int p = 0; p < providers.length; p++)
            skip = skip ?? providers[p].history_prefix ();
        foreach (var id in history.recent (8, null, skip)) {
            var item = lookup (id);
            if (item != null) {
                item.section = "Recent";
                items.add (item);
            }
        }
    }

    private void update_header (Gtk.ListBoxRow row, Gtk.ListBoxRow? before) {
        var header = ((ResultRow) row).header;
        if (before != null && ((ResultRow) before).header == header) {
            row.set_header (null);
            return;
        }
        var current = row.get_header () as Gtk.Label;
        if (current != null && current.label == header)
            return;
        var label = new Gtk.Label (header);
        label.xalign = 0;
        label.ellipsize = Pango.EllipsizeMode.END;
        label.get_style_context ().add_class ("section");
        row.set_header (label);
    }

    private Item? selected_item () {
        if (form != null)
            return null;
        if (grid_mode ())
            return glyph_grid.selected_item ();
        var row = list.get_selected_row () as ResultRow;
        return row != null ? row.item : null;
    }

    private void move_selection (Gtk.ListBox box, int delta) {
        var row = box.get_selected_row ();
        var index = row != null ? row.get_index () : 0;
        if (box == list) {
            /* Rows not made yet: past the end, or wrapping to the last. */
            if (delta == -1 && index == 0)
                show_rows (results.length);
            else if (delta > 0 && index + delta >= shown_rows - 1)
                show_rows (index + delta + ROW_BATCH);
        }
        var n = (int) box.get_children ().length ();
        if (n == 0)
            return;
        var next = index + delta;
        /* Single steps wrap around, pages stop at the ends. */
        if (delta.abs () == 1)
            next = (next + n) % n;
        else
            next = next.clamp (0, n - 1);
        var target = box.get_row_at_index (next);
        box.select_row (target);
        if (box != list)
            return;
        if (target.get_allocated_height () > 1) {
            scroll_to (scroller, target, target.get_header ());
        } else {
            /* Just made: scroll once it has a place in the list. */
            Idle.add (() => {
                if (list.get_selected_row () == target)
                    scroll_to (scroller, target, target.get_header ());
                return Source.REMOVE;
            });
        }
    }

    private void move_grid (int delta) {
        glyph_grid.move (delta);
        var adj = grid_scroller.vadjustment;
        var y = glyph_grid.selected_y ();
        if (y - GlyphGrid.PADDING < adj.value)
            adj.value = y - GlyphGrid.PADDING;
        else if (y + GlyphGrid.CELL + GlyphGrid.PADDING > adj.value + adj.page_size)
            adj.value = y + GlyphGrid.CELL + GlyphGrid.PADDING - adj.page_size;
    }

    private void scroll_to (Gtk.ScrolledWindow sw, Gtk.Widget widget, Gtk.Widget? header) {
        Gtk.Allocation a;
        widget.get_allocation (out a);
        var top = a.y;
        if (header != null) {
            Gtk.Allocation h;
            header.get_allocation (out h);
            top = h.y;
        }
        var adj = sw.vadjustment;
        if (top < adj.value)
            adj.value = top;
        else if (a.y + a.height > adj.value + adj.page_size)
            adj.value = a.y + a.height - adj.page_size;
    }

    /* ---- actions ---- */

    /* The item's own actions, then alias and hotkey ones. */
    private GenericArray<ItemAction> all_actions (Item item) {
        var all = new GenericArray<ItemAction> ();
        for (int i = 0; i < item.actions.length; i++)
            all.add (item.actions[i]);
        if (!item.customizable)
            return all;
        var id = item.id;
        var alias = config.alias_of (id);
        all.add (ItemAction.showing (alias != null ? "Edit Alias…" : "Set Alias…", alias_form (item)));
        if (alias != null)
            all.add (new ItemAction ("Remove Alias", () => config.set_alias (id, "")).staying_open ());
        if (Config.hotkeys_supported ()) {
            var hotkey = config.hotkey_of (id);
            all.add (ItemAction.showing (hotkey != null ? "Change Hotkey…" : "Set Hotkey…", hotkey_form (item)));
            if (hotkey != null)
                all.add (new ItemAction ("Remove Hotkey", () => config.set_hotkey (id, "")).staying_open ());
        }
        return all;
    }

    private Form alias_form (Item item) {
        var id = item.id;
        var form = new Form ("Alias for %s".printf (item.title), "Save",
            (values) => config.set_alias (id, values["alias"]));
        form.add (new FormField ("alias", "Alias", config.alias_of (id) ?? "", "one word, e.g. mp"));
        return form;
    }

    private Form hotkey_form (Item item) {
        var id = item.id;
        var form = new Form ("Hotkey for %s".printf (item.title), "Save",
            (values) => config.set_hotkey (id, values["hotkey"]));
        var field = form.add (new FormField ("hotkey", "Hotkey", config.hotkey_of (id) ?? "",
            "Press a key combination"));
        field.hotkey = true;
        return form;
    }

    private void run_index (Item item, int index) {
        if (index < item.actions.length)
            run_action (item, item.actions[index]);
    }

    private void run_action (Item item, ItemAction action) {
        if (action.confirm && confirming != action) {
            confirming = action;
            update_footer ();
            return;
        }
        if (action.opens != null) {
            if (item.remember)
                history.used (item.id);
            close_actions ();
            enter_scope (action.opens);
            return;
        }
        /* The search is trimmed, so "gh " finds the same item as "gh":
         * the second Enter must not just complete again. */
        if (action.complete != null && entry.text != action.complete) {
            close_actions ();
            entry.text = action.complete;
            entry.set_position (-1);
            return;
        }
        if (action.form != null) {
            close_actions ();
            show_form (action.form);
            return;
        }
        try {
            action.run ();
        } catch (Error e) {
            confirming = null;
            show_error ("%s failed: %s".printf (action.title, e.message));
            return;
        }
        if (item.remember)
            history.used (item.id);
        if (action.keep_open) {
            for (int p = 0; p < providers.length; p++)
                providers[p].reload ();
            refresh ();
        } else {
            hide_launcher ();
        }
    }

    private void show_error (string message) {
        status.label = message;
        status.get_style_context ().add_class ("error");
    }

    private void toggle_actions () {
        if (actions_revealer.reveal_child) {
            close_actions ();
            return;
        }
        var item = selected_item ();
        if (item == null)
            return;
        actions_list.foreach ((row) => row.destroy ());
        var all = all_actions (item);
        for (int i = 0; i < all.length; i++)
            actions_list.add (new ActionRow (all[i], i));
        actions_list.show_all ();
        actions_list.select_row (actions_list.get_row_at_index (0));
        actions_title.label = item.title;
        actions_revealer.reveal_child = true;
        actions_hint.get_style_context ().add_class ("active");
    }

    private void close_actions () {
        actions_revealer.reveal_child = false;
        actions_hint.get_style_context ().remove_class ("active");
    }

    private void update_footer () {
        var item = selected_item ();
        var row = list.get_selected_row ();
        if (row != null) {
            if (confirming != null)
                row.get_style_context ().add_class ("confirm");
            else
                row.get_style_context ().remove_class ("confirm");
        }
        if (form != null) {
            primary_hint.visible = true;
            primary_title.label = form.submit_title;
            actions_hint.visible = false;
        } else {
            primary_hint.visible = item != null && item.actions.length > 0;
            actions_hint.visible = item != null;
            if (primary_hint.visible)
                primary_title.label = item.actions[0].title;
        }
        actions_separator.visible = actions_hint.visible && primary_hint.visible;
        clipboard_button.visible = scope == null && form == null;

        var style = status.get_style_context ();
        style.remove_class ("error");
        style.remove_class ("warning");
        if (confirming != null) {
            status.label = "Press ↵ again to %s".printf (confirming.title.down ());
            style.add_class ("warning");
        } else if (form != null) {
            status.label = "Esc to cancel";
        } else if (item != null && item.actions.length > 0 && item.actions[0].complete != null
                   && entry.text == item.actions[0].complete) {
            /* After completing an alias: say what comes next. */
            status.label = "Type your search, then ↵";
            primary_title.label = item.actions[0].title;
        } else if (grid_mode () && item != null) {
            /* Grid cells have no text: name the selected one. */
            status.label = item.title;
        } else {
            status.label = "";
        }
    }

    /* ---- forms ---- */

    private void show_form (Form f) {
        form = f;
        form_page.foreach ((w) => w.destroy ());
        form_entries = new GenericArray<Gtk.Entry> ();

        var grid = new Gtk.Grid ();
        grid.row_spacing = 10;
        grid.column_spacing = 16;
        for (int i = 0; i < f.fields.length; i++) {
            var field = f.fields[i];
            var label = new Gtk.Label (field.label);
            label.xalign = 1;
            label.get_style_context ().add_class ("field-label");
            grid.attach (label, 0, i);
            var e = new Gtk.Entry ();
            e.hexpand = true;
            e.placeholder_text = field.placeholder;
            if (field.hotkey) {
                e.editable = false;
                e.get_style_context ().add_class ("hotkey");
                e.set_data<string> ("accel", field.value);
                e.text = field.value != "" ? Config.label_of (field.value) : "";
            } else {
                e.text = field.value;
            }
            e.set_data<string> ("key", field.key);
            e.set_data<bool> ("hotkey", field.hotkey);
            form_entries.add (e);
            grid.attach (e, 1, i);
        }
        form_page.pack_start (grid, false, false, 0);

        form_error = new Gtk.Label ("");
        form_error.xalign = 0;
        form_error.wrap = true;
        form_error.get_style_context ().add_class ("form-error");
        form_page.pack_start (form_error, false, false, 0);

        form_page.show_all ();
        stack.visible_child_name = "form";
        /* The search bar shows the form's title instead of the query, and
         * keeps the window's height. */
        query_overlay.set_child_visible (false);
        scope_pill.label = f.title;
        scope_pill.show ();
        if (form_entries.length > 0) {
            form_entries[0].grab_focus ();
            form_entries[0].set_position (-1);
        }
        update_footer ();
    }

    private void close_form (bool refresh_results = true) {
        if (form == null)
            return;
        form = null;
        query_overlay.set_child_visible (true);
        set_scope (scope);
        entry.grab_focus ();
        entry.set_position (-1);
        if (refresh_results)
            refresh ();
    }

    private void submit_form () {
        var values = new HashTable<string, string> (str_hash, str_equal);
        for (int i = 0; i < form_entries.length; i++) {
            var e = form_entries[i];
            var key = e.get_data<string> ("key");
            values[key] = e.get_data<bool> ("hotkey") ? (e.get_data<string> ("accel") ?? "") : e.text;
        }
        var f = form;
        try {
            f.submit (values);
        } catch (Error e) {
            form_error.label = e.message;
            return;
        }
        if (f.hide_after) {
            close_form (false);
            hide_launcher ();
        } else {
            for (int p = 0; p < providers.length; p++)
                providers[p].reload ();
            /* Done: back to an empty search (Esc keeps the query instead). */
            close_form (false);
            if (entry.text != "")
                entry.text = "";
            else
                refresh ();
        }
    }

    /* A hotkey field records the next key combination. */
    private bool capture_hotkey (Gtk.Entry field, Gdk.EventKey e) {
        if (e.is_modifier != 0)
            return true;
        var state = e.state;
        var keymap = Gdk.Keymap.get_for_display (get_display ());
        keymap.add_virtual_modifiers (ref state);
        var mods = state & Gtk.accelerator_get_default_mod_mask ();
        /* Common layouts put Super and Hyper (or Alt and Meta) on the same
         * real modifier, so both come set: keep the usual name. */
        if (Gdk.ModifierType.SUPER_MASK in mods)
            mods &= ~Gdk.ModifierType.HYPER_MASK;
        if (Gdk.ModifierType.MOD1_MASK in mods)
            mods &= ~Gdk.ModifierType.META_MASK;
        if (mods == 0) {
            switch (e.keyval) {
            case Gdk.Key.Tab:
            case Gdk.Key.ISO_Left_Tab:
                return false;
            case Gdk.Key.BackSpace:
            case Gdk.Key.Delete:
                field.set_data<string> ("accel", "");
                field.text = "";
                return true;
            }
            if (e.keyval < Gdk.Key.F1 || e.keyval > Gdk.Key.F35) {
                form_error.label = "Use a modifier too: Super, Ctrl or Alt";
                return true;
            }
        }
        /* The unshifted key: Super+Shift+1, not Super+Shift+exclam. */
        uint key = Gdk.keyval_to_lower (e.keyval);
        uint base_key;
        int effective_group, level;
        Gdk.ModifierType consumed;
        if (keymap.translate_keyboard_state (e.hardware_keycode, 0, e.group,
                out base_key, out effective_group, out level, out consumed))
            key = base_key;
        var accel = Gtk.accelerator_name (key, mods);
        field.set_data<string> ("accel", accel);
        field.text = Gtk.accelerator_get_label (key, mods);
        form_error.label = "";
        return true;
    }

    /* ---- input ---- */

    private bool on_key (Gdk.EventKey e) {
        if (form != null)
            return on_form_key (e);

        var mods = e.state & Gtk.accelerator_get_default_mod_mask ();
        var ctrl = mods == Gdk.ModifierType.CONTROL_MASK;
        var u = (unichar) Gdk.keyval_to_unicode (e.keyval);
        var typing = u != 0 && u.isprint ()
            && (mods & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.MOD1_MASK)) == 0;
        if (!typing)
            flush_refresh ();
        var panel = actions_revealer.reveal_child;
        var target = panel ? actions_list : list;
        var grid = grid_mode () && !panel;

        switch (e.keyval) {
        case Gdk.Key.Escape:
            if (panel)
                close_actions ();
            else if (entry.text != "")
                entry.text = "";
            else if (scope != null)
                leave_scope ();
            else
                hide_launcher ();
            return true;
        case Gdk.Key.BackSpace:
            if (scope != null && entry.text == "" && !panel) {
                leave_scope ();
                return true;
            }
            break;
        case Gdk.Key.Left:
        case Gdk.Key.Right:
            if (grid) {
                move_grid (e.keyval == Gdk.Key.Left ? -1 : 1);
                return true;
            }
            break;
        case Gdk.Key.Down:
        case Gdk.Key.Up:
        case Gdk.Key.Page_Down:
        case Gdk.Key.Page_Up:
            var step = e.keyval == Gdk.Key.Down || e.keyval == Gdk.Key.Up ? 1 : PAGE;
            var sign = e.keyval == Gdk.Key.Down || e.keyval == Gdk.Key.Page_Down ? 1 : -1;
            if (grid)
                move_grid (sign * (step == 1 ? 1 : 4) * glyph_grid.columns);
            else
                move_selection (target, sign * step);
            return true;
        case Gdk.Key.Return:
        case Gdk.Key.KP_Enter:
        case Gdk.Key.ISO_Enter:
            var item = selected_item ();
            if (item == null)
                return true;
            if (panel) {
                var row = actions_list.get_selected_row () as ActionRow;
                if (row != null)
                    run_action (item, row.action);
            } else {
                run_index (item, ctrl ? 1 : 0);
            }
            return true;
        }

        if (Gdk.keyval_to_lower (e.keyval) == Gdk.Key.v
            && mods == (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK) && scope != clipboard_provider) {
            open_clipboard ();
            return true;
        }

        if (Gdk.keyval_to_lower (e.keyval) == Gdk.Key.f && !panel
            && (ctrl || mods == (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK))
            && scope != null && scope.filters ().length > 0) {
            cycle_filter (ctrl ? 1 : -1);
            return true;
        }

        if (ctrl) {
            switch (Gdk.keyval_to_lower (e.keyval)) {
            case Gdk.Key.k:
                toggle_actions ();
                return true;
            case Gdk.Key.n:
            case Gdk.Key.j:
                if (grid)
                    move_grid (1);
                else
                    move_selection (target, 1);
                return true;
            case Gdk.Key.p:
                if (grid)
                    move_grid (-1);
                else
                    move_selection (target, -1);
                return true;
            }
        }

        var item = selected_item ();
        if (item != null && mods != 0) {
            var key = Gdk.keyval_to_lower (e.keyval);
            for (int i = 0; i < item.actions.length; i++) {
                var action = item.actions[i];
                if (action.key != 0 && action.key == key && action.mods == mods) {
                    run_action (item, action);
                    return true;
                }
            }
        }

        /* Typing goes back to the search. */
        if (panel)
            close_actions ();
        return false;
    }

    private bool on_form_key (Gdk.EventKey e) {
        switch (e.keyval) {
        case Gdk.Key.Escape:
            close_form ();
            return true;
        case Gdk.Key.Return:
        case Gdk.Key.KP_Enter:
        case Gdk.Key.ISO_Enter:
            submit_form ();
            return true;
        }
        var focused = get_focus () as Gtk.Entry;
        if (focused != null && focused.get_data<bool> ("hotkey"))
            return capture_hotkey (focused, e);
        return false;
    }

    /* Clicks on the transparent margin around the frame close it. */
    private bool on_button (Gdk.EventButton e) {
        if (e.window != get_window ())
            return false;
        Gtk.Allocation a;
        frame.get_allocation (out a);
        if (e.x < a.x || e.y < a.y || e.x >= a.x + a.width || e.y >= a.y + a.height) {
            hide_launcher ();
            return true;
        }
        return false;
    }
}

}
