/*
 * Copyright (C) 2026 Ukay Khing Marma
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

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
 * A scope (Action.opens) searches a single provider, shown as a pill in
 * the search field; Backspace on an empty query or Esc leaves it.
 *
 * On Wayland it's a layer-shell overlay with exclusive keyboard; on X11 an
 * undecorated window that hides when it loses focus. */
#include <gdk/gdkx.h>
#include <gdk/gdkkeysyms.h>
#include <gtk-layer-shell/gtk-layer-shell.h>
#include "koi-launcher.h"

#define WIDTH 720
#define LIST_HEIGHT 400
#define PAGE 8
#define DETAIL_LIST_WIDTH 290
/* Rows are made this many at a time, more as the list scrolls: a scope
 * like Clipboard History can have hundreds of results. */
#define ROW_BATCH 30
#define FIRST_ROWS 16   /* a screenful and a bit */
#define PLACEHOLDER "Search for apps and commands…"

typedef struct {
    GtkWidget *window;
    GtkWidget *frame;
    GtkWidget *query_box;
    GtkWidget *query_overlay;
    GtkWidget *entry;
    GtkWidget *placeholder_label;
    GtkWidget *scope_pill;
    GtkWidget *stack;
    GtkWidget *list;
    GtkWidget *list_placeholder;
    GtkWidget *scroller;
    GtkWidget *detail_pane;
    GtkWidget *detail_separator;
    GtkWidget *filter_combo;
    gboolean filling_filters;
    /* The current results; rows exist for the first shown_rows. */
    GPtrArray *results;
    int shown_rows;
    gchar *results_query;
    guint refresh_source;
    guint detail_source;
    gboolean grid_filled;
    GtkWidget *glyph_grid;
    GtkWidget *grid_scroller;
    GtkWidget *form_page;
    GtkWidget *actions_revealer;
    GtkWidget *actions_title;
    GtkWidget *actions_list;
    GtkWidget *status;
    GtkWidget *clipboard_button;
    Provider *clipboard_provider;
    GtkWidget *primary_title;
    GtkWidget *primary_hint;
    GtkWidget *actions_hint;
    GtkWidget *actions_separator;

    GPtrArray *providers;   /* of Provider, live as long as the window */
    History *history;
    /* Waiting for a second Enter (a ref). */
    Action *confirming;
    /* Searching only this provider. */
    Provider *scope;
    Form *form;             /* a ref, or NULL */
    GPtrArray *form_entries;
    GtkWidget *form_error;
    gboolean layer_shell;
    gboolean composited;
    gboolean frosted;
} Launcher;

static void refresh (Launcher *l);
static void refresh_soon (Launcher *l);
static void update_footer (Launcher *l);
static void update_detail (Launcher *l);
static void show_rows (Launcher *l, int upto);
static void run_index (Launcher *l, Item *item, int index);
static void run_action (Launcher *l, Item *item, Action *action);
static void close_actions (Launcher *l);
static void hide_launcher (Launcher *l);
static void show_launcher (Launcher *l);
static void mark_effects (Launcher *l);
static void enter_scope (Launcher *l, Provider *provider);
static Item *selected_item (Launcher *l);

static Launcher *
launcher_of (GtkWidget *window)
{
    return g_object_get_data (G_OBJECT (window), "launcher");
}

static const gchar *
entry_text (Launcher *l)
{
    return gtk_entry_get_text (GTK_ENTRY (l->entry));
}

static void
set_confirming (Launcher *l, Action *a)
{
    if (a != NULL)
        action_ref (a);
    if (l->confirming != NULL)
        action_unref (l->confirming);
    l->confirming = a;
}

static void
add_class (GtkWidget *w, const gchar *name)
{
    gtk_style_context_add_class (gtk_widget_get_style_context (w), name);
}

static void
remove_class (GtkWidget *w, const gchar *name)
{
    gtk_style_context_remove_class (gtk_widget_get_style_context (w), name);
}

static void
destroy_widget (GtkWidget *widget, gpointer data)
{
    gtk_widget_destroy (widget);
}

static void
destroy_children (GtkWidget *container)
{
    gtk_container_foreach (GTK_CONTAINER (container), destroy_widget, NULL);
}

static guint
filter_count (Provider *p)
{
    const gchar *const *names = p != NULL ? provider_filters (p) : NULL;
    return names != NULL ? g_strv_length ((gchar **) names) : 0;
}

/* ---- rows ---- */

static GtkWidget *
keys_box (const gchar *const *caps)
{
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 3);
    for (int i = 0; caps != NULL && caps[i] != NULL; i++) {
        GtkWidget *l = gtk_label_new (caps[i]);
        add_class (l, "key");
        gtk_box_pack_start (GTK_BOX (box), l, FALSE, FALSE, 0);
    }
    return box;
}

static GtkWidget *
row_label (const gchar *text, const gchar *style)
{
    GtkWidget *l = gtk_label_new (text);
    gtk_label_set_xalign (GTK_LABEL (l), 0);
    gtk_label_set_ellipsize (GTK_LABEL (l), PANGO_ELLIPSIZE_END);
    gtk_label_set_single_line_mode (GTK_LABEL (l), TRUE);
    add_class (l, style);
    return l;
}

static Item *
row_item (GtkListBoxRow *row)
{
    return g_object_get_data (G_OBJECT (row), "item");
}

static const gchar *
row_header (GtkListBoxRow *row)
{
    return g_object_get_data (G_OBJECT (row), "header");
}

static GtkWidget *
result_row_new (Item *item, const gchar *header, gboolean compact)
{
    GtkWidget *row = gtk_list_box_row_new ();
    g_object_set_data_full (G_OBJECT (row), "item", item_ref (item), (GDestroyNotify) item_unref);
    g_object_set_data_full (G_OBJECT (row), "header", g_strdup (header), g_free);
    gtk_widget_set_can_focus (row, FALSE);
    add_class (row, "result");
    if (item->style != NULL)
        add_class (row, item->style);

    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
    if (item->glyph != NULL) {
        GtkWidget *glyph = gtk_label_new (item->glyph);
        gtk_label_set_width_chars (GTK_LABEL (glyph), 2);
        add_class (glyph, "glyph-icon");
        gtk_box_pack_start (GTK_BOX (box), glyph, FALSE, FALSE, 0);
    } else {
        GtkWidget *image = gtk_image_new ();
        if (item->icon != NULL)
            gtk_image_set_from_gicon (GTK_IMAGE (image), item->icon, GTK_ICON_SIZE_BUTTON);
        else
            gtk_image_set_from_icon_name (GTK_IMAGE (image), "application-x-executable", GTK_ICON_SIZE_BUTTON);
        gtk_image_set_pixel_size (GTK_IMAGE (image), compact ? 20 : 24);
        gtk_box_pack_start (GTK_BOX (box), image, FALSE, FALSE, 0);
    }

    gboolean has_subtitle = item->subtitle != NULL && item->subtitle[0] != '\0';
    gtk_box_pack_start (GTK_BOX (box), row_label (item->title, "title"), !has_subtitle, !has_subtitle, 0);
    if (has_subtitle) {
        GtkWidget *subtitle = row_label (item->subtitle, "subtitle");
        /* Beside a preview pane: shortened from the left (a file's folder). */
        if (compact)
            gtk_label_set_ellipsize (GTK_LABEL (subtitle), PANGO_ELLIPSIZE_START);
        gtk_box_pack_start (GTK_BOX (box), subtitle, TRUE, TRUE, 0);
    }
    /* Beside a preview pane there's only room for the title and subtitle. */
    if (compact) {
        gtk_container_add (GTK_CONTAINER (row), box);
        return row;
    }
    if (item->accessory != NULL)
        gtk_box_pack_end (GTK_BOX (box), row_label (item->accessory, "accessory"), FALSE, FALSE, 0);
    if (item->customizable) {
        gchar *hotkey = config_hotkey_of (item->id);
        if (hotkey != NULL) {
            gchar *label = config_label_of (hotkey);
            gchar **caps = g_strsplit (label, "+", -1);
            gtk_box_pack_end (GTK_BOX (box), keys_box ((const gchar *const *) caps), FALSE, FALSE, 0);
            g_strfreev (caps);
            g_free (label);
            g_free (hotkey);
        }
        gchar *alias = config_alias_of (item->id);
        if (alias != NULL) {
            GtkWidget *tag = gtk_label_new (alias);
            add_class (tag, "alias");
            gtk_box_pack_end (GTK_BOX (box), tag, FALSE, FALSE, 0);
            g_free (alias);
        }
    }
    gtk_container_add (GTK_CONTAINER (row), box);
    return row;
}

/* Key caps for an action: Enter, Ctrl+Enter, or its own shortcut. */
static GtkWidget *
shortcut_keys (Action *action, int index)
{
    const gchar *caps[5] = { NULL };
    int n = 0;
    if (index == 0) {
        caps[n++] = "↵";
    } else if (index == 1) {
        caps[n++] = "Ctrl";
        caps[n++] = "↵";
    } else if (action->key != 0) {
        if (action->mods & GDK_CONTROL_MASK)
            caps[n++] = "Ctrl";
        if (action->mods & GDK_SHIFT_MASK)
            caps[n++] = "Shift";
        if (action->mods & GDK_MOD1_MASK)
            caps[n++] = "Alt";
        caps[n++] = gdk_keyval_name (gdk_keyval_to_upper (action->key));
    }
    return keys_box (caps);
}

static Action *
row_action (GtkListBoxRow *row)
{
    return g_object_get_data (G_OBJECT (row), "action");
}

static GtkWidget *
action_row_new (Action *action, int index)
{
    GtkWidget *row = gtk_list_box_row_new ();
    g_object_set_data_full (G_OBJECT (row), "action", action_ref (action), (GDestroyNotify) action_unref);
    gtk_widget_set_can_focus (row, FALSE);
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *title = gtk_label_new (action->title);
    gtk_label_set_xalign (GTK_LABEL (title), 0);
    gtk_label_set_ellipsize (GTK_LABEL (title), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start (GTK_BOX (box), title, TRUE, TRUE, 0);
    gtk_box_pack_end (GTK_BOX (box), shortcut_keys (action, index), FALSE, FALSE, 0);
    gtk_container_add (GTK_CONTAINER (row), box);
    return row;
}

/* ---- ListScroller: beside a preview pane the list keeps one width (a
 * Box would otherwise give it more or less room depending on what the
 * rows contain) ---- */

typedef struct {
    GtkScrolledWindow parent;
    int fixed_width;
} ListScroller;

typedef struct {
    GtkScrolledWindowClass parent;
} ListScrollerClass;

static GType list_scroller_get_type (void);
G_DEFINE_TYPE (ListScroller, list_scroller, GTK_TYPE_SCROLLED_WINDOW)

static void
list_scroller_get_preferred_width (GtkWidget *widget, int *minimum, int *natural)
{
    GTK_WIDGET_CLASS (list_scroller_parent_class)->get_preferred_width (widget, minimum, natural);
    ListScroller *s = (ListScroller *) widget;
    if (s->fixed_width > 0)
        *minimum = *natural = s->fixed_width;
}

static void
list_scroller_get_preferred_width_for_height (GtkWidget *widget, int height, int *minimum, int *natural)
{
    GTK_WIDGET_CLASS (list_scroller_parent_class)->get_preferred_width_for_height (widget, height, minimum,
                                                                                  natural);
    ListScroller *s = (ListScroller *) widget;
    if (s->fixed_width > 0)
        *minimum = *natural = s->fixed_width;
}

static void
list_scroller_class_init (ListScrollerClass *klass)
{
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);
    widget_class->get_preferred_width = list_scroller_get_preferred_width;
    widget_class->get_preferred_width_for_height = list_scroller_get_preferred_width_for_height;
}

static void
list_scroller_init (ListScroller *s)
{
    s->fixed_width = -1;
}

/* ---- building ---- */

static void
on_filter_changed (GtkComboBox *combo, Launcher *l)
{
    int active = gtk_combo_box_get_active (combo);
    if (l->filling_filters || l->scope == NULL || active < 0)
        return;
    provider_set_filter (l->scope, active);
    refresh (l);
    gtk_entry_grab_focus_without_selecting (GTK_ENTRY (l->entry));
}

static void
on_entry_changed (GtkEditable *editable, Launcher *l)
{
    gtk_widget_set_visible (l->placeholder_label, entry_text (l)[0] == '\0');
    refresh_soon (l);
}

/* Scopes with previews: a narrow list and the selected item's preview. */
static gboolean
detail_mode (Launcher *l)
{
    return l->scope != NULL && provider_detail_view (l->scope) && l->form == NULL;
}

static void
build_detail (Launcher *l)
{
    destroy_children (l->detail_pane);
    if (!detail_mode (l))
        return;
    GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (l->list));
    Item *item = row != NULL ? row_item (row) : NULL;
    if (item != NULL && item->detail != NULL) {
        GtkWidget *widget = item->detail (item->detail_data);
        gtk_box_pack_start (GTK_BOX (l->detail_pane), widget, TRUE, TRUE, 0);
        gtk_widget_show_all (widget);
    }
}

static gboolean
detail_idle (gpointer data)
{
    Launcher *l = data;
    l->detail_source = 0;
    build_detail (l);
    return G_SOURCE_REMOVE;
}

/* After the list has redrawn, and only for the row that stays
 * selected: holding ↓ through files doesn't load every image. */
static void
update_detail (Launcher *l)
{
    if (l->detail_source != 0)
        g_source_remove (l->detail_source);
    l->detail_source = g_idle_add (detail_idle, l);
}

static void
update_header (GtkListBoxRow *row, GtkListBoxRow *before, gpointer data)
{
    const gchar *header = row_header (row);
    if (before != NULL && g_strcmp0 (row_header (before), header) == 0) {
        gtk_list_box_row_set_header (row, NULL);
        return;
    }
    GtkWidget *current = gtk_list_box_row_get_header (row);
    if (GTK_IS_LABEL (current) && g_strcmp0 (gtk_label_get_label (GTK_LABEL (current)), header) == 0)
        return;
    GtkWidget *label = gtk_label_new (header);
    gtk_label_set_xalign (GTK_LABEL (label), 0);
    gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
    add_class (label, "section");
    gtk_list_box_row_set_header (row, label);
}

static void
on_row_activated (GtkListBox *box, GtkListBoxRow *row, Launcher *l)
{
    run_index (l, row_item (row), 0);
}

static void
on_row_selected (GtkListBox *box, GtkListBoxRow *row, Launcher *l)
{
    set_confirming (l, NULL);
    update_footer (l);
    update_detail (l);
}

/* Near the end: make the next rows. */
static void
on_list_scrolled (GtkAdjustment *adj, Launcher *l)
{
    if (l->shown_rows < (int) l->results->len
        && gtk_adjustment_get_value (adj) + gtk_adjustment_get_page_size (adj) > gtk_adjustment_get_upper (adj) - 200)
        show_rows (l, l->shown_rows + ROW_BATCH);
}

static GtkWidget *
build_list (Launcher *l)
{
    l->list = gtk_list_box_new ();
    add_class (l->list, "results");
    gtk_widget_set_can_focus (l->list, FALSE);
    gtk_list_box_set_selection_mode (GTK_LIST_BOX (l->list), GTK_SELECTION_BROWSE);
    gtk_list_box_set_activate_on_single_click (GTK_LIST_BOX (l->list), TRUE);
    gtk_list_box_set_header_func (GTK_LIST_BOX (l->list), update_header, l, NULL);
    g_signal_connect (l->list, "row-activated", G_CALLBACK (on_row_activated), l);
    g_signal_connect (l->list, "row-selected", G_CALLBACK (on_row_selected), l);
    l->list_placeholder = gtk_label_new ("No results");
    gtk_label_set_justify (GTK_LABEL (l->list_placeholder), GTK_JUSTIFY_CENTER);
    add_class (l->list_placeholder, "placeholder");
    gtk_widget_show (l->list_placeholder);
    gtk_list_box_set_placeholder (GTK_LIST_BOX (l->list), l->list_placeholder);

    l->scroller = g_object_new (list_scroller_get_type (), "hadjustment", NULL, "vadjustment", NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (l->scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add (GTK_CONTAINER (l->scroller), l->list);
    g_signal_connect (gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (l->scroller)), "value-changed",
                      G_CALLBACK (on_list_scrolled), l);

    GtkWidget *page = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start (GTK_BOX (page), l->scroller, TRUE, TRUE, 0);
    l->detail_separator = gtk_separator_new (GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_no_show_all (l->detail_separator, TRUE);
    gtk_box_pack_start (GTK_BOX (page), l->detail_separator, FALSE, FALSE, 0);
    l->detail_pane = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (l->detail_pane, "detail-pane");
    gtk_widget_set_no_show_all (l->detail_pane, TRUE);
    gtk_box_pack_start (GTK_BOX (page), l->detail_pane, TRUE, TRUE, 0);
    return page;
}

static void
on_grid_activated (GtkWidget *grid, gpointer item, Launcher *l)
{
    run_index (l, item, 0);
}

static void
on_grid_selection_changed (GtkWidget *grid, Launcher *l)
{
    set_confirming (l, NULL);
    update_footer (l);
}

static GtkWidget *
build_grid (Launcher *l)
{
    l->glyph_grid = glyph_grid_new ();
    g_signal_connect (l->glyph_grid, "activated", G_CALLBACK (on_grid_activated), l);
    g_signal_connect (l->glyph_grid, "selection-changed", G_CALLBACK (on_grid_selection_changed), l);
    l->grid_scroller = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (l->grid_scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add (GTK_CONTAINER (l->grid_scroller), l->glyph_grid);
    return l->grid_scroller;
}

static void
on_action_row_activated (GtkListBox *box, GtkListBoxRow *row, Launcher *l)
{
    Item *item = selected_item (l);
    if (item != NULL)
        run_action (l, item, row_action (row));
}

static GtkWidget *
build_actions_panel (Launcher *l)
{
    l->actions_revealer = gtk_revealer_new ();
    gtk_revealer_set_transition_type (GTK_REVEALER (l->actions_revealer), GTK_REVEALER_TRANSITION_TYPE_CROSSFADE);
    gtk_revealer_set_transition_duration (GTK_REVEALER (l->actions_revealer), 120);
    gtk_widget_set_halign (l->actions_revealer, GTK_ALIGN_END);
    gtk_widget_set_valign (l->actions_revealer, GTK_ALIGN_END);
    GtkWidget *panel = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (panel, "actions-panel");
    l->actions_title = gtk_label_new ("");
    gtk_label_set_xalign (GTK_LABEL (l->actions_title), 0);
    gtk_label_set_ellipsize (GTK_LABEL (l->actions_title), PANGO_ELLIPSIZE_END);
    add_class (l->actions_title, "section");
    gtk_box_pack_start (GTK_BOX (panel), l->actions_title, FALSE, FALSE, 0);
    l->actions_list = gtk_list_box_new ();
    add_class (l->actions_list, "actions");
    gtk_widget_set_can_focus (l->actions_list, FALSE);
    gtk_list_box_set_selection_mode (GTK_LIST_BOX (l->actions_list), GTK_SELECTION_BROWSE);
    gtk_list_box_set_activate_on_single_click (GTK_LIST_BOX (l->actions_list), TRUE);
    g_signal_connect (l->actions_list, "row-activated", G_CALLBACK (on_action_row_activated), l);
    gtk_box_pack_start (GTK_BOX (panel), l->actions_list, FALSE, FALSE, 0);
    gtk_container_add (GTK_CONTAINER (l->actions_revealer), panel);
    return l->actions_revealer;
}

static void
open_clipboard (Launcher *l)
{
    close_actions (l);
    enter_scope (l, l->clipboard_provider);
    gtk_entry_grab_focus_without_selecting (GTK_ENTRY (l->entry));
}

static void
on_clipboard_clicked (GtkButton *button, Launcher *l)
{
    open_clipboard (l);
}

static GtkWidget *
build_footer (Launcher *l)
{
    GtkWidget *footer = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
    add_class (footer, "footer");
    /* Clipboard History, one click (or Ctrl+Shift+V) away. */
    l->clipboard_button = gtk_button_new ();
    gtk_widget_set_can_focus (l->clipboard_button, FALSE);
    gtk_button_set_relief (GTK_BUTTON (l->clipboard_button), GTK_RELIEF_NONE);
    gtk_widget_set_tooltip_text (l->clipboard_button, "Clipboard History (Ctrl+Shift+V)");
    add_class (l->clipboard_button, "footer-button");
    GtkWidget *button_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start (GTK_BOX (button_box), gtk_image_new_from_icon_name ("edit-paste-symbolic", GTK_ICON_SIZE_MENU),
                        FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (button_box), gtk_label_new ("Clipboard History"), FALSE, FALSE, 0);
    gtk_container_add (GTK_CONTAINER (l->clipboard_button), button_box);
    g_signal_connect (l->clipboard_button, "clicked", G_CALLBACK (on_clipboard_clicked), l);
    gtk_widget_set_no_show_all (l->clipboard_button, TRUE);
    gtk_widget_show_all (button_box);
    gtk_box_pack_start (GTK_BOX (footer), l->clipboard_button, FALSE, FALSE, 0);

    l->status = gtk_label_new ("");
    gtk_label_set_xalign (GTK_LABEL (l->status), 0);
    gtk_label_set_ellipsize (GTK_LABEL (l->status), PANGO_ELLIPSIZE_END);
    add_class (l->status, "status");
    gtk_box_pack_start (GTK_BOX (footer), l->status, TRUE, TRUE, 0);

    static const gchar *const ctrl_k[] = { "Ctrl", "K", NULL };
    l->actions_hint = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    add_class (l->actions_hint, "hint");
    gtk_box_pack_start (GTK_BOX (l->actions_hint), gtk_label_new ("Actions"), FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (l->actions_hint), keys_box (ctrl_k), FALSE, FALSE, 0);
    gtk_box_pack_end (GTK_BOX (footer), l->actions_hint, FALSE, FALSE, 0);
    l->actions_separator = gtk_separator_new (GTK_ORIENTATION_VERTICAL);
    gtk_box_pack_end (GTK_BOX (footer), l->actions_separator, FALSE, FALSE, 0);

    static const gchar *const enter[] = { "↵", NULL };
    l->primary_hint = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    add_class (l->primary_hint, "hint");
    l->primary_title = gtk_label_new ("");
    gtk_box_pack_start (GTK_BOX (l->primary_hint), l->primary_title, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (l->primary_hint), keys_box (enter), FALSE, FALSE, 0);
    gtk_box_pack_end (GTK_BOX (footer), l->primary_hint, FALSE, FALSE, 0);
    return footer;
}

static void
build (Launcher *l)
{
    l->frame = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (l->frame, "launcher");
    gtk_widget_set_size_request (l->frame, WIDTH, -1);

    /* GTK 3 hides an entry's placeholder while it has focus, and this
     * one always has: draw it as a label on top instead. */
    l->query_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    add_class (l->query_box, "query-box");
    GtkWidget *search_icon = gtk_image_new_from_icon_name ("system-search-symbolic", GTK_ICON_SIZE_MENU);
    add_class (search_icon, "search-icon");
    gtk_box_pack_start (GTK_BOX (l->query_box), search_icon, FALSE, FALSE, 0);
    l->scope_pill = gtk_label_new ("");
    gtk_widget_set_valign (l->scope_pill, GTK_ALIGN_CENTER);
    add_class (l->scope_pill, "scope-pill");
    gtk_widget_set_no_show_all (l->scope_pill, TRUE);
    gtk_box_pack_start (GTK_BOX (l->query_box), l->scope_pill, FALSE, FALSE, 0);
    l->entry = gtk_entry_new ();
    add_class (l->entry, "query");
    l->placeholder_label = gtk_label_new (PLACEHOLDER);
    gtk_widget_set_halign (l->placeholder_label, GTK_ALIGN_START);
    add_class (l->placeholder_label, "query-placeholder");
    l->query_overlay = gtk_overlay_new ();
    gtk_container_add (GTK_CONTAINER (l->query_overlay), l->entry);
    gtk_overlay_add_overlay (GTK_OVERLAY (l->query_overlay), l->placeholder_label);
    gtk_overlay_set_overlay_pass_through (GTK_OVERLAY (l->query_overlay), l->placeholder_label, TRUE);
    gtk_box_pack_start (GTK_BOX (l->query_box), l->query_overlay, TRUE, TRUE, 0);
    l->filter_combo = gtk_combo_box_text_new ();
    gtk_widget_set_valign (l->filter_combo, GTK_ALIGN_CENTER);
    gtk_widget_set_focus_on_click (l->filter_combo, FALSE);
    gtk_widget_set_can_focus (l->filter_combo, FALSE);
    gtk_widget_set_tooltip_text (l->filter_combo, "Filter (Ctrl+F)");
    add_class (l->filter_combo, "filter");
    gtk_widget_set_no_show_all (l->filter_combo, TRUE);
    g_signal_connect (l->filter_combo, "changed", G_CALLBACK (on_filter_changed), l);
    gtk_box_pack_end (GTK_BOX (l->query_box), l->filter_combo, FALSE, FALSE, 0);
    g_signal_connect (l->entry, "changed", G_CALLBACK (on_entry_changed), l);
    gtk_box_pack_start (GTK_BOX (l->frame), l->query_box, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (l->frame), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    l->stack = gtk_stack_new ();
    gtk_widget_set_size_request (l->stack, -1, LIST_HEIGHT);
    gtk_stack_add_named (GTK_STACK (l->stack), build_list (l), "list");
    gtk_stack_add_named (GTK_STACK (l->stack), build_grid (l), "grid");
    l->form_page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (l->form_page, "form");
    gtk_stack_add_named (GTK_STACK (l->stack), l->form_page, "form");

    GtkWidget *overlay = gtk_overlay_new ();
    gtk_container_add (GTK_CONTAINER (overlay), l->stack);
    gtk_overlay_add_overlay (GTK_OVERLAY (overlay), build_actions_panel (l));
    gtk_box_pack_start (GTK_BOX (l->frame), overlay, TRUE, TRUE, 0);
    gtk_box_pack_start (GTK_BOX (l->frame), build_footer (l), FALSE, FALSE, 0);

    gtk_container_add (GTK_CONTAINER (l->window), l->frame);
    gtk_widget_show_all (l->frame);
    gtk_revealer_set_reveal_child (GTK_REVEALER (l->actions_revealer), FALSE);
}

/* ---- look: solid, own shadow or frosted (see launcher.css) ---- */

/* Is picom running from koi-compositor? Its pid file names it. */
static gboolean
koi_compositor_running (void)
{
    gchar *path = g_build_filename (g_get_user_runtime_dir (), "koi-compositor.pid", NULL);
    gchar *pid = NULL, *comm = NULL;
    gboolean running = FALSE;
    if (g_file_get_contents (path, &pid, NULL, NULL)) {
        gchar *proc = g_strdup_printf ("/proc/%s/comm", g_strstrip (pid));
        if (g_file_get_contents (proc, &comm, NULL, NULL))
            running = g_strcmp0 (g_strstrip (comm), "picom") == 0;
        g_free (proc);
    }
    g_free (comm);
    g_free (pid);
    g_free (path);
    return running;
}

static void
update_look (Launcher *l)
{
    GdkScreen *screen = gtk_widget_get_screen (l->window);
    GdkVisual *rgba = gdk_screen_get_rgba_visual (screen);
    l->composited = rgba != NULL && gdk_screen_is_composited (screen);
    /* Frosted only where koi-compositor's picom honours _KOI_EFFECTS;
     * layer-shell (Wayland) keeps the frame's own shadow. */
    l->frosted = l->composited && !l->layer_shell && koi_compositor_running ();
    gtk_widget_set_visual (l->window, l->composited ? rgba : gdk_screen_get_system_visual (screen));
    if (l->composited && !l->frosted)
        add_class (l->window, "composited");
    else
        remove_class (l->window, "composited");
    if (l->frosted)
        add_class (l->window, "frosted");
    else
        remove_class (l->window, "frosted");
}

static gboolean
look_is_stale (Launcher *l)
{
    GdkScreen *screen = gtk_widget_get_screen (l->window);
    gboolean now_composited = gdk_screen_get_rgba_visual (screen) != NULL && gdk_screen_is_composited (screen);
    gboolean now_frosted = now_composited && !l->layer_shell && koi_compositor_running ();
    return now_composited != l->composited || now_frosted != l->frosted;
}

/* A new visual needs a new X window: unrealize while hidden. */
static void
restyle (Launcher *l)
{
    if (!look_is_stale (l) || l->layer_shell)
        return;
    gboolean was_visible = gtk_widget_get_visible (l->window);
    if (was_visible)
        hide_launcher (l);
    if (gtk_widget_get_realized (l->window))
        gtk_widget_unrealize (l->window);
    update_look (l);
    if (was_visible)
        show_launcher (l);
}

static gboolean
restyle_later (gpointer data)
{
    restyle (data);
    return G_SOURCE_REMOVE;
}

/* koi-compositor's picom may write its pid a moment after it takes the screen. */
static void
on_composited_changed (GdkScreen *screen, Launcher *l)
{
    g_timeout_add (500, restyle_later, l);
}

/* Format-32 properties are C longs on the client side. */
static void
set_cardinals (GdkWindow *win, const gchar *name, const gulong *values, int n)
{
    gdk_property_change (win, gdk_atom_intern (name, FALSE), gdk_atom_intern ("CARDINAL", FALSE), 32,
                         GDK_PROP_MODE_REPLACE, (const guchar *) values, n);
}

/* Tells the compositor about the frame (X11 only):
 *  frosted: _KOI_EFFECTS = 1 (blur + shadow) and _KOI_CORNER_RADIUS,
 *    the frame's own radius, so picom rounds them to match;
 *  own shadow: _GTK_FRAME_EXTENTS = the margin, so compositors leave
 *    the transparent margin alone (no box shadow or blur around it). */
static void
mark_effects (Launcher *l)
{
    GdkWindow *win = gtk_widget_get_window (l->window);
    if (win == NULL || !GDK_IS_X11_WINDOW (win))
        return;
    GtkStyleContext *ctx = gtk_widget_get_style_context (l->frame);
    GtkStateFlags state = gtk_style_context_get_state (ctx);
    if (l->frosted) {
        GValue radius = G_VALUE_INIT;
        gtk_style_context_get_property (ctx, "border-radius", state, &radius);
        gulong one = 1;
        gulong r = (gulong) g_value_get_int (&radius);
        g_value_unset (&radius);
        set_cardinals (win, "_KOI_EFFECTS", &one, 1);
        set_cardinals (win, "_KOI_CORNER_RADIUS", &r, 1);
    } else {
        gdk_property_delete (win, gdk_atom_intern ("_KOI_EFFECTS", FALSE));
        gdk_property_delete (win, gdk_atom_intern ("_KOI_CORNER_RADIUS", FALSE));
    }
    if (l->composited && !l->frosted) {
        GtkBorder m;
        gtk_style_context_get_margin (ctx, state, &m);
        gulong extents[4] = { (gulong) m.left, (gulong) m.right, (gulong) m.top, (gulong) m.bottom };
        set_cardinals (win, "_GTK_FRAME_EXTENTS", extents, 4);
    } else {
        gdk_property_delete (win, gdk_atom_intern ("_GTK_FRAME_EXTENTS", FALSE));
    }
}

static void
on_realize (GtkWidget *window, Launcher *l)
{
    mark_effects (l);
}

/* A new theme can bring a new radius: tell the compositor. */
static void
on_frame_style_updated (GtkWidget *frame, Launcher *l)
{
    if (gtk_widget_get_realized (l->window))
        mark_effects (l);
}

/* ---- scopes ---- */

static void
set_scope (Launcher *l, Provider *provider)
{
    gboolean changed = l->scope != provider;
    l->scope = provider;
    gtk_label_set_text (GTK_LABEL (l->scope_pill), provider != NULL ? provider_scope_title (provider) : "");
    gtk_widget_set_visible (l->scope_pill, provider != NULL);
    gtk_label_set_text (GTK_LABEL (l->placeholder_label),
                        provider != NULL ? provider_scope_placeholder (provider) : PLACEHOLDER);
    if (changed) {
        /* A fresh scope starts unfiltered. */
        l->filling_filters = TRUE;
        gtk_combo_box_text_remove_all (GTK_COMBO_BOX_TEXT (l->filter_combo));
        const gchar *const *names = provider != NULL ? provider_filters (provider) : NULL;
        guint n = filter_count (provider);
        for (guint i = 0; i < n; i++)
            gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (l->filter_combo), names[i]);
        if (n > 0) {
            gtk_combo_box_set_active (GTK_COMBO_BOX (l->filter_combo), 0);
            provider_set_filter (provider, 0);
        }
        gtk_widget_set_visible (l->filter_combo, n > 0);
        l->filling_filters = FALSE;
    }
    gboolean detail = detail_mode (l);
    gtk_container_child_set (GTK_CONTAINER (gtk_widget_get_parent (l->scroller)), l->scroller, "expand", !detail,
                             NULL);
    ((ListScroller *) l->scroller)->fixed_width = detail ? DETAIL_LIST_WIDTH : -1;
    gtk_widget_queue_resize (l->scroller);
    gtk_widget_set_visible (l->detail_separator, detail);
    gtk_widget_set_visible (l->detail_pane, detail);
}

/* Empties the query, which refreshes; or refreshes if it was empty. */
static void
clear_query (Launcher *l)
{
    if (entry_text (l)[0] != '\0')
        gtk_entry_set_text (GTK_ENTRY (l->entry), "");
    else
        refresh (l);
}

/* Ctrl+F: the next filter (Shift: the previous one). */
static void
cycle_filter (Launcher *l, int delta)
{
    int n = (int) filter_count (l->scope);
    if (n == 0)
        return;
    int active = gtk_combo_box_get_active (GTK_COMBO_BOX (l->filter_combo));
    gtk_combo_box_set_active (GTK_COMBO_BOX (l->filter_combo), (active + delta + n) % n);
}

static void
enter_scope (Launcher *l, Provider *provider)
{
    set_scope (l, provider);
    clear_query (l);
}

static void
leave_scope (Launcher *l)
{
    set_scope (l, NULL);
    clear_query (l);
}

/* ---- results ---- */

static gboolean
grid_mode (Launcher *l)
{
    return l->scope != NULL && provider_grid (l->scope);
}

static gboolean
refresh_idle (gpointer data)
{
    Launcher *l = data;
    l->refresh_source = 0;
    refresh (l);
    return G_SOURCE_REMOVE;
}

/* Typing: one search after the keys already queued (fast typing, key
 * repeat), still before the next frame is drawn. */
static void
refresh_soon (Launcher *l)
{
    if (l->refresh_source != 0)
        return;
    l->refresh_source = g_idle_add_full (G_PRIORITY_HIGH_IDLE, refresh_idle, l, NULL);
}

/* Before a key acts on the results, they must match the query. */
static void
flush_refresh (Launcher *l)
{
    if (l->refresh_source != 0)
        refresh (l);
}

static Item *
lookup (Launcher *l, const gchar *id)
{
    for (guint p = 0; p < l->providers->len; p++) {
        Item *item = provider_lookup (g_ptr_array_index (l->providers, p), id);
        if (item != NULL)
            return item;
    }
    return NULL;
}

static int
compare_items (gconstpointer pa, gconstpointer pb)
{
    const Item *a = *(Item *const *) pa;
    const Item *b = *(Item *const *) pb;
    if (a->group != b->group)
        return (int) a->group - (int) b->group;
    if (a->score != b->score)
        return a->score > b->score ? -1 : 1;
    return g_utf8_collate (a->title, b->title);
}

static void
search (Launcher *l, const gchar *query, GPtrArray *items)
{
    for (guint p = 0; p < l->providers->len; p++)
        provider_search (g_ptr_array_index (l->providers, p), query, items);
    for (guint i = 0; i < items->len; i++) {
        Item *item = g_ptr_array_index (items, i);
        if (item->remember)
            item->score += 0.3 * history_boost (l->history, item->id);
    }

    /* An alias typed exactly puts its item first. */
    Item *aliased = NULL;
    gchar *alias_id = config_id_for_alias (query);
    if (alias_id != NULL) {
        for (guint i = 0; i < items->len && aliased == NULL; i++) {
            Item *item = g_ptr_array_index (items, i);
            if (g_strcmp0 (item->id, alias_id) == 0 && item->group == GROUP_NORMAL)
                aliased = item;
        }
        if (aliased == NULL) {
            aliased = lookup (l, alias_id);
            if (aliased != NULL)
                g_ptr_array_add (items, aliased);
        }
        g_free (alias_id);
    }

    /* A strong match hides the loose ones ("shut" finds Shut Down,
     * not every app with "shortcuts" in its keywords). */
    double best = 0;
    for (guint i = 0; i < items->len; i++) {
        Item *item = g_ptr_array_index (items, i);
        if (item->group == GROUP_NORMAL && item != aliased)
            best = MAX (best, item->score);
    }
    double cutoff = MAX (0.2, 0.4 * best);
    for (int i = (int) items->len - 1; i >= 0; i--) {
        Item *item = g_ptr_array_index (items, i);
        if (item->group == GROUP_NORMAL && item != aliased && item->score < cutoff)
            g_ptr_array_remove_index (items, i);
    }
    if (aliased != NULL)
        aliased->score = 100;

    g_ptr_array_sort (items, compare_items);
}

/* The empty search: only what was used recently, like Raycast's root
 * view. Everything else is a search away. */
static void
browse (Launcher *l, GPtrArray *items)
{
    /* Providers with their own recents (emoji) keep them to themselves. */
    const gchar *skip = NULL;
    for (guint p = 0; p < l->providers->len && skip == NULL; p++)
        skip = provider_history_prefix (g_ptr_array_index (l->providers, p));
    gchar **recent = history_recent (l->history, 8, NULL, skip);
    for (int i = 0; recent[i] != NULL; i++) {
        Item *item = lookup (l, recent[i]);
        if (item != NULL) {
            item_set (&item->section, "Recent");
            g_ptr_array_add (items, item);
        }
    }
    g_strfreev (recent);
}

static void
show_rows (Launcher *l, int upto)
{
    upto = MIN (upto, (int) l->results->len);
    gboolean compact = detail_mode (l);
    for (; l->shown_rows < upto; l->shown_rows++) {
        Item *item = g_ptr_array_index (l->results, l->shown_rows);
        const gchar *header;
        /* Scopes keep their own sections (dates, kinds) while searching. */
        if (l->results_query[0] == '\0' || item->group != GROUP_NORMAL || l->scope != NULL)
            header = item->section;
        else
            header = "Results";
        GtkWidget *row = result_row_new (item, header, compact);
        gtk_widget_show_all (row);
        gtk_container_add (GTK_CONTAINER (l->list), row);
    }
}

static void
refresh (Launcher *l)
{
    if (l->refresh_source != 0) {
        g_source_remove (l->refresh_source);
        l->refresh_source = 0;
    }
    if (l->form != NULL)
        return;
    set_confirming (l, NULL);
    close_actions (l);
    gchar *query = g_strstrip (g_strdup (entry_text (l)));
    GPtrArray *items = items_new ();
    if (l->scope != NULL) {
        if (query[0] == '\0')
            provider_browse_scope (l->scope, items);
        else
            provider_search_scope (l->scope, query, items);
    } else if (query[0] == '\0') {
        browse (l, items);
    } else {
        search (l, query, items);
    }

    if (grid_mode (l)) {
        glyph_grid_set_items (l->glyph_grid, items);
        g_ptr_array_unref (items);
        g_free (query);
        l->grid_filled = TRUE;
        gtk_adjustment_set_value (gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (l->grid_scroller)), 0);
        gtk_stack_set_visible_child_name (GTK_STACK (l->stack), "grid");
    } else {
        /* Don't keep two thousand emoji around after leaving the grid. */
        if (l->grid_filled) {
            l->grid_filled = FALSE;
            GPtrArray *none = items_new ();
            glyph_grid_set_items (l->glyph_grid, none);
            g_ptr_array_unref (none);
        }
        destroy_children (l->list);
        g_ptr_array_unref (l->results);
        l->results = items;
        g_free (l->results_query);
        l->results_query = query;
        l->shown_rows = 0;
        show_rows (l, FIRST_ROWS);
        const gchar *text;
        if (query[0] == '\0' && l->scope == NULL)
            text = "Nothing recent yet\nType to search apps, commands, emoji and more";
        else if (query[0] == '\0' && filter_count (l->scope) > 0
                 && gtk_combo_box_get_active (GTK_COMBO_BOX (l->filter_combo)) > 0)
            text = "Nothing here\nCtrl+F changes the filter";
        else if (query[0] == '\0')
            text = "Nothing here yet";
        else
            text = "No results";
        gtk_label_set_text (GTK_LABEL (l->list_placeholder), text);
        GtkListBoxRow *first = gtk_list_box_get_row_at_index (GTK_LIST_BOX (l->list), 0);
        if (first != NULL)
            gtk_list_box_select_row (GTK_LIST_BOX (l->list), first);
        else
            update_detail (l);
        gtk_adjustment_set_value (gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (l->scroller)), 0);
        gtk_stack_set_visible_child_name (GTK_STACK (l->stack), "list");
    }
    update_footer (l);
}

/* ---- selection ---- */

static Item *
selected_item (Launcher *l)
{
    if (l->form != NULL)
        return NULL;
    if (grid_mode (l))
        return glyph_grid_selected_item (l->glyph_grid);
    GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (l->list));
    return row != NULL ? row_item (row) : NULL;
}

static void
scroll_to (GtkWidget *sw, GtkWidget *widget, GtkWidget *header)
{
    GtkAllocation a;
    gtk_widget_get_allocation (widget, &a);
    int top = a.y;
    if (header != NULL) {
        GtkAllocation h;
        gtk_widget_get_allocation (header, &h);
        top = h.y;
    }
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (sw));
    double value = gtk_adjustment_get_value (adj);
    double page = gtk_adjustment_get_page_size (adj);
    if (top < value)
        gtk_adjustment_set_value (adj, top);
    else if (a.y + a.height > value + page)
        gtk_adjustment_set_value (adj, a.y + a.height - page);
}

typedef struct {
    Launcher *l;
    GtkWidget *target;
} ScrollLater;

static gboolean
scroll_later (gpointer data)
{
    ScrollLater *s = data;
    GtkListBoxRow *row = GTK_LIST_BOX_ROW (s->target);
    if ((GtkWidget *) gtk_list_box_get_selected_row (GTK_LIST_BOX (s->l->list)) == s->target)
        scroll_to (s->l->scroller, s->target, gtk_list_box_row_get_header (row));
    g_object_unref (s->target);
    g_free (s);
    return G_SOURCE_REMOVE;
}

static void
move_selection (Launcher *l, GtkWidget *box, int delta)
{
    GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (box));
    int index = row != NULL ? gtk_list_box_row_get_index (row) : 0;
    if (box == l->list) {
        /* Rows not made yet: past the end, or wrapping to the last. */
        if (delta == -1 && index == 0)
            show_rows (l, l->results->len);
        else if (delta > 0 && index + delta >= l->shown_rows - 1)
            show_rows (l, index + delta + ROW_BATCH);
    }
    GList *children = gtk_container_get_children (GTK_CONTAINER (box));
    int n = (int) g_list_length (children);
    g_list_free (children);
    if (n == 0)
        return;
    int next = index + delta;
    /* Single steps wrap around, pages stop at the ends. */
    if (ABS (delta) == 1)
        next = (next + n) % n;
    else
        next = CLAMP (next, 0, n - 1);
    GtkListBoxRow *target = gtk_list_box_get_row_at_index (GTK_LIST_BOX (box), next);
    gtk_list_box_select_row (GTK_LIST_BOX (box), target);
    if (box != l->list)
        return;
    if (gtk_widget_get_allocated_height (GTK_WIDGET (target)) > 1) {
        scroll_to (l->scroller, GTK_WIDGET (target), gtk_list_box_row_get_header (target));
    } else {
        /* Just made: scroll once it has a place in the list. */
        ScrollLater *s = g_new (ScrollLater, 1);
        s->l = l;
        s->target = g_object_ref (GTK_WIDGET (target));
        g_idle_add (scroll_later, s);
    }
}

static void
move_grid (Launcher *l, int delta)
{
    glyph_grid_move (l->glyph_grid, delta);
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (l->grid_scroller));
    int y = glyph_grid_selected_y (l->glyph_grid);
    double value = gtk_adjustment_get_value (adj);
    double page = gtk_adjustment_get_page_size (adj);
    if (y - GLYPH_GRID_PADDING < value)
        gtk_adjustment_set_value (adj, y - GLYPH_GRID_PADDING);
    else if (y + GLYPH_GRID_CELL + GLYPH_GRID_PADDING > value + page)
        gtk_adjustment_set_value (adj, y + GLYPH_GRID_CELL + GLYPH_GRID_PADDING - page);
}

/* ---- actions ---- */

static gboolean
remove_alias (gpointer id, GError **error)
{
    return config_set_alias (id, "", error);
}

static gboolean
remove_hotkey (gpointer id, GError **error)
{
    return config_set_hotkey (id, "", error);
}

static gboolean
submit_alias (GHashTable *values, gpointer id, GError **error)
{
    return config_set_alias (id, g_hash_table_lookup (values, "alias"), error);
}

static gboolean
submit_hotkey (GHashTable *values, gpointer id, GError **error)
{
    return config_set_hotkey (id, g_hash_table_lookup (values, "hotkey"), error);
}

static Form *
alias_form (Item *item)
{
    gchar *title = g_strdup_printf ("Alias for %s", item->title);
    Form *form = form_new (title, "Save", submit_alias, g_strdup (item->id), g_free);
    gchar *alias = config_alias_of (item->id);
    form_add (form, "alias", "Alias", alias, "one word, e.g. mp");
    g_free (alias);
    g_free (title);
    return form;
}

static Form *
hotkey_form (Item *item)
{
    gchar *title = g_strdup_printf ("Hotkey for %s", item->title);
    Form *form = form_new (title, "Save", submit_hotkey, g_strdup (item->id), g_free);
    gchar *hotkey = config_hotkey_of (item->id);
    FormField *field = form_add (form, "hotkey", "Hotkey", hotkey, "Press a key combination");
    field->hotkey = TRUE;
    g_free (hotkey);
    g_free (title);
    return form;
}

static void
add_form_action (GPtrArray *all, const gchar *title, Form *form)
{
    g_ptr_array_add (all, action_showing (title, form));
    form_unref (form);
}

/* The item's own actions, then alias and hotkey ones (new refs). */
static GPtrArray *
all_actions (Item *item)
{
    GPtrArray *all = g_ptr_array_new_with_free_func ((GDestroyNotify) action_unref);
    for (guint i = 0; i < item->actions->len; i++)
        g_ptr_array_add (all, action_ref (g_ptr_array_index (item->actions, i)));
    if (!item->customizable)
        return all;
    gchar *alias = config_alias_of (item->id);
    add_form_action (all, alias != NULL ? "Edit Alias…" : "Set Alias…", alias_form (item));
    if (alias != NULL)
        g_ptr_array_add (all, action_staying_open (action_new ("Remove Alias", remove_alias, g_strdup (item->id),
                                                               g_free)));
    g_free (alias);
    if (config_hotkeys_supported ()) {
        gchar *hotkey = config_hotkey_of (item->id);
        add_form_action (all, hotkey != NULL ? "Change Hotkey…" : "Set Hotkey…", hotkey_form (item));
        if (hotkey != NULL)
            g_ptr_array_add (all, action_staying_open (action_new ("Remove Hotkey", remove_hotkey,
                                                                   g_strdup (item->id), g_free)));
        g_free (hotkey);
    }
    return all;
}

static void
run_index (Launcher *l, Item *item, int index)
{
    if (index < (int) item->actions->len)
        run_action (l, item, g_ptr_array_index (item->actions, index));
}

static void
show_error (Launcher *l, const gchar *message)
{
    gtk_label_set_text (GTK_LABEL (l->status), message);
    add_class (l->status, "error");
}

static void
reload_providers (Launcher *l)
{
    for (guint p = 0; p < l->providers->len; p++)
        provider_reload (g_ptr_array_index (l->providers, p));
}

static void show_form (Launcher *l, Form *f);

static void
run_action (Launcher *l, Item *item, Action *action)
{
    if (action->confirm && l->confirming != action) {
        set_confirming (l, action);
        update_footer (l);
        return;
    }
    /* Refreshing destroys the rows holding these. */
    item_ref (item);
    action_ref (action);
    if (action->opens != NULL) {
        if (item->remember)
            history_used (l->history, item->id);
        close_actions (l);
        enter_scope (l, action->opens);
        /* The search is trimmed, so "gh " finds the same item as "gh":
         * the second Enter must not just complete again. */
    } else if (action->complete != NULL && g_strcmp0 (entry_text (l), action->complete) != 0) {
        close_actions (l);
        gtk_entry_set_text (GTK_ENTRY (l->entry), action->complete);
        gtk_editable_set_position (GTK_EDITABLE (l->entry), -1);
    } else if (action->form != NULL) {
        close_actions (l);
        show_form (l, action->form);
    } else {
        GError *error = NULL;
        if (!action_run (action, &error)) {
            set_confirming (l, NULL);
            gchar *message = g_strdup_printf ("%s failed: %s", action->title,
                                              error != NULL ? error->message : "unknown error");
            show_error (l, message);
            g_free (message);
            g_clear_error (&error);
        } else {
            if (item->remember)
                history_used (l->history, item->id);
            if (action->keep_open) {
                reload_providers (l);
                refresh (l);
            } else {
                hide_launcher (l);
            }
        }
    }
    action_unref (action);
    item_unref (item);
}

static void
toggle_actions (Launcher *l)
{
    if (gtk_revealer_get_reveal_child (GTK_REVEALER (l->actions_revealer))) {
        close_actions (l);
        return;
    }
    Item *item = selected_item (l);
    if (item == NULL)
        return;
    destroy_children (l->actions_list);
    GPtrArray *all = all_actions (item);
    for (guint i = 0; i < all->len; i++)
        gtk_container_add (GTK_CONTAINER (l->actions_list), action_row_new (g_ptr_array_index (all, i), (int) i));
    g_ptr_array_unref (all);
    gtk_widget_show_all (l->actions_list);
    gtk_list_box_select_row (GTK_LIST_BOX (l->actions_list),
                             gtk_list_box_get_row_at_index (GTK_LIST_BOX (l->actions_list), 0));
    gtk_label_set_text (GTK_LABEL (l->actions_title), item->title);
    gtk_revealer_set_reveal_child (GTK_REVEALER (l->actions_revealer), TRUE);
    add_class (l->actions_hint, "active");
}

static void
close_actions (Launcher *l)
{
    gtk_revealer_set_reveal_child (GTK_REVEALER (l->actions_revealer), FALSE);
    remove_class (l->actions_hint, "active");
}

static void
update_footer (Launcher *l)
{
    Item *item = selected_item (l);
    GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (l->list));
    if (row != NULL) {
        if (l->confirming != NULL)
            add_class (GTK_WIDGET (row), "confirm");
        else
            remove_class (GTK_WIDGET (row), "confirm");
    }
    Action *first = item != NULL && item->actions->len > 0 ? g_ptr_array_index (item->actions, 0) : NULL;
    if (l->form != NULL) {
        gtk_widget_set_visible (l->primary_hint, TRUE);
        gtk_label_set_text (GTK_LABEL (l->primary_title), l->form->submit_title);
        gtk_widget_set_visible (l->actions_hint, FALSE);
    } else {
        gtk_widget_set_visible (l->primary_hint, first != NULL);
        gtk_widget_set_visible (l->actions_hint, item != NULL);
        if (first != NULL)
            gtk_label_set_text (GTK_LABEL (l->primary_title), first->title);
    }
    gtk_widget_set_visible (l->actions_separator,
                            gtk_widget_get_visible (l->actions_hint) && gtk_widget_get_visible (l->primary_hint));
    gtk_widget_set_visible (l->clipboard_button, l->scope == NULL && l->form == NULL);

    remove_class (l->status, "error");
    remove_class (l->status, "warning");
    if (l->confirming != NULL) {
        gchar *down = g_utf8_strdown (l->confirming->title, -1);
        gchar *text = g_strdup_printf ("Press ↵ again to %s", down);
        gtk_label_set_text (GTK_LABEL (l->status), text);
        g_free (text);
        g_free (down);
        add_class (l->status, "warning");
    } else if (l->form != NULL) {
        gtk_label_set_text (GTK_LABEL (l->status), "Esc to cancel");
    } else if (first != NULL && first->complete != NULL && g_strcmp0 (entry_text (l), first->complete) == 0) {
        /* After completing an alias: say what comes next. */
        gtk_label_set_text (GTK_LABEL (l->status), "Type your search, then ↵");
        gtk_label_set_text (GTK_LABEL (l->primary_title), first->title);
    } else if (grid_mode (l) && item != NULL) {
        /* Grid cells have no text: name the selected one. */
        gtk_label_set_text (GTK_LABEL (l->status), item->title);
    } else {
        gtk_label_set_text (GTK_LABEL (l->status), "");
    }
}

/* ---- forms ---- */

static void
show_form (Launcher *l, Form *f)
{
    form_ref (f);
    if (l->form != NULL)
        form_unref (l->form);
    l->form = f;
    destroy_children (l->form_page);
    g_ptr_array_set_size (l->form_entries, 0);

    GtkWidget *grid = gtk_grid_new ();
    gtk_grid_set_row_spacing (GTK_GRID (grid), 10);
    gtk_grid_set_column_spacing (GTK_GRID (grid), 16);
    for (guint i = 0; i < f->fields->len; i++) {
        FormField *field = g_ptr_array_index (f->fields, i);
        GtkWidget *label = gtk_label_new (field->label);
        gtk_label_set_xalign (GTK_LABEL (label), 1);
        add_class (label, "field-label");
        gtk_grid_attach (GTK_GRID (grid), label, 0, (int) i, 1, 1);
        GtkWidget *e = gtk_entry_new ();
        gtk_widget_set_hexpand (e, TRUE);
        gtk_entry_set_placeholder_text (GTK_ENTRY (e), field->placeholder);
        if (field->hotkey) {
            gtk_editable_set_editable (GTK_EDITABLE (e), FALSE);
            add_class (e, "hotkey");
            g_object_set_data_full (G_OBJECT (e), "accel", g_strdup (field->value), g_free);
            if (field->value[0] != '\0') {
                gchar *text = config_label_of (field->value);
                gtk_entry_set_text (GTK_ENTRY (e), text);
                g_free (text);
            }
        } else {
            gtk_entry_set_text (GTK_ENTRY (e), field->value);
        }
        g_object_set_data_full (G_OBJECT (e), "key", g_strdup (field->key), g_free);
        g_object_set_data (G_OBJECT (e), "hotkey", GINT_TO_POINTER (field->hotkey));
        g_ptr_array_add (l->form_entries, e);
        gtk_grid_attach (GTK_GRID (grid), e, 1, (int) i, 1, 1);
    }
    gtk_box_pack_start (GTK_BOX (l->form_page), grid, FALSE, FALSE, 0);

    l->form_error = gtk_label_new ("");
    gtk_label_set_xalign (GTK_LABEL (l->form_error), 0);
    gtk_label_set_line_wrap (GTK_LABEL (l->form_error), TRUE);
    add_class (l->form_error, "form-error");
    gtk_box_pack_start (GTK_BOX (l->form_page), l->form_error, FALSE, FALSE, 0);

    gtk_widget_show_all (l->form_page);
    gtk_stack_set_visible_child_name (GTK_STACK (l->stack), "form");
    /* The search bar shows the form's title instead of the query, and
     * keeps the window's height. */
    gtk_widget_set_child_visible (l->query_overlay, FALSE);
    gtk_label_set_text (GTK_LABEL (l->scope_pill), f->title);
    gtk_widget_show (l->scope_pill);
    if (l->form_entries->len > 0) {
        GtkWidget *first = g_ptr_array_index (l->form_entries, 0);
        gtk_widget_grab_focus (first);
        gtk_editable_set_position (GTK_EDITABLE (first), -1);
    }
    update_footer (l);
}

static void
close_form (Launcher *l, gboolean refresh_results)
{
    if (l->form == NULL)
        return;
    form_unref (l->form);
    l->form = NULL;
    g_ptr_array_set_size (l->form_entries, 0);
    gtk_widget_set_child_visible (l->query_overlay, TRUE);
    set_scope (l, l->scope);
    gtk_widget_grab_focus (l->entry);
    gtk_editable_set_position (GTK_EDITABLE (l->entry), -1);
    if (refresh_results)
        refresh (l);
}

static void
submit_form (Launcher *l)
{
    GHashTable *values = g_hash_table_new_full (g_str_hash, g_str_equal, NULL, g_free);
    for (guint i = 0; i < l->form_entries->len; i++) {
        GObject *e = g_ptr_array_index (l->form_entries, i);
        const gchar *key = g_object_get_data (e, "key");
        const gchar *value;
        if (GPOINTER_TO_INT (g_object_get_data (e, "hotkey"))) {
            value = g_object_get_data (e, "accel");
            if (value == NULL)
                value = "";
        } else {
            value = gtk_entry_get_text (GTK_ENTRY (e));
        }
        g_hash_table_insert (values, (gpointer) key, g_strdup (value));
    }
    Form *f = form_ref (l->form);
    GError *error = NULL;
    gboolean ok = form_submit (f, values, &error);
    g_hash_table_unref (values);
    if (!ok) {
        gtk_label_set_text (GTK_LABEL (l->form_error), error != NULL ? error->message : "Not saved");
        g_clear_error (&error);
    } else if (f->hide_after) {
        close_form (l, FALSE);
        hide_launcher (l);
    } else {
        reload_providers (l);
        /* Done: back to an empty search (Esc keeps the query instead). */
        close_form (l, FALSE);
        clear_query (l);
    }
    form_unref (f);
}

/* A hotkey field records the next key combination. */
static gboolean
capture_hotkey (Launcher *l, GtkWidget *field, GdkEventKey *e)
{
    if (e->is_modifier)
        return TRUE;
    GdkModifierType state = e->state;
    GdkKeymap *keymap = gdk_keymap_get_for_display (gtk_widget_get_display (l->window));
    gdk_keymap_add_virtual_modifiers (keymap, &state);
    GdkModifierType mods = state & gtk_accelerator_get_default_mod_mask ();
    /* Common layouts put Super and Hyper (or Alt and Meta) on the same
     * real modifier, so both come set: keep the usual name. */
    if (mods & GDK_SUPER_MASK)
        mods &= ~GDK_HYPER_MASK;
    if (mods & GDK_MOD1_MASK)
        mods &= ~GDK_META_MASK;
    if (mods == 0) {
        switch (e->keyval) {
        case GDK_KEY_Tab:
        case GDK_KEY_ISO_Left_Tab:
            return FALSE;
        case GDK_KEY_BackSpace:
        case GDK_KEY_Delete:
            g_object_set_data_full (G_OBJECT (field), "accel", g_strdup (""), g_free);
            gtk_entry_set_text (GTK_ENTRY (field), "");
            return TRUE;
        default:
            break;
        }
        if (e->keyval < GDK_KEY_F1 || e->keyval > GDK_KEY_F35) {
            gtk_label_set_text (GTK_LABEL (l->form_error), "Use a modifier too: Super, Ctrl or Alt");
            return TRUE;
        }
    }
    /* The unshifted key: Super+Shift+1, not Super+Shift+exclam. */
    guint key = gdk_keyval_to_lower (e->keyval);
    guint base_key;
    int effective_group, level;
    GdkModifierType consumed;
    if (gdk_keymap_translate_keyboard_state (keymap, e->hardware_keycode, 0, e->group, &base_key,
                                             &effective_group, &level, &consumed))
        key = base_key;
    g_object_set_data_full (G_OBJECT (field), "accel", gtk_accelerator_name (key, mods), g_free);
    gchar *label = gtk_accelerator_get_label (key, mods);
    gtk_entry_set_text (GTK_ENTRY (field), label);
    g_free (label);
    gtk_label_set_text (GTK_LABEL (l->form_error), "");
    return TRUE;
}

/* ---- input ---- */

static gboolean
on_form_key (Launcher *l, GdkEventKey *e)
{
    switch (e->keyval) {
    case GDK_KEY_Escape:
        close_form (l, TRUE);
        return TRUE;
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter:
    case GDK_KEY_ISO_Enter:
        submit_form (l);
        return TRUE;
    default:
        break;
    }
    GtkWidget *focused = gtk_window_get_focus (GTK_WINDOW (l->window));
    if (GTK_IS_ENTRY (focused) && GPOINTER_TO_INT (g_object_get_data (G_OBJECT (focused), "hotkey")))
        return capture_hotkey (l, focused, e);
    return FALSE;
}

static gboolean
on_key (GtkWidget *window, GdkEventKey *e, Launcher *l)
{
    if (l->form != NULL)
        return on_form_key (l, e);

    GdkModifierType mods = e->state & gtk_accelerator_get_default_mod_mask ();
    gboolean ctrl = mods == GDK_CONTROL_MASK;
    gunichar u = gdk_keyval_to_unicode (e->keyval);
    gboolean typing = u != 0 && g_unichar_isprint (u) && (mods & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) == 0;
    if (!typing)
        flush_refresh (l);
    gboolean panel = gtk_revealer_get_reveal_child (GTK_REVEALER (l->actions_revealer));
    GtkWidget *target = panel ? l->actions_list : l->list;
    gboolean grid = grid_mode (l) && !panel;
    guint lower = gdk_keyval_to_lower (e->keyval);

    switch (e->keyval) {
    case GDK_KEY_Escape:
        if (panel)
            close_actions (l);
        else if (entry_text (l)[0] != '\0')
            gtk_entry_set_text (GTK_ENTRY (l->entry), "");
        else if (l->scope != NULL)
            leave_scope (l);
        else
            hide_launcher (l);
        return TRUE;
    case GDK_KEY_BackSpace:
        if (l->scope != NULL && entry_text (l)[0] == '\0' && !panel) {
            leave_scope (l);
            return TRUE;
        }
        break;
    case GDK_KEY_Left:
    case GDK_KEY_Right:
        if (grid) {
            move_grid (l, e->keyval == GDK_KEY_Left ? -1 : 1);
            return TRUE;
        }
        break;
    case GDK_KEY_Down:
    case GDK_KEY_Up:
    case GDK_KEY_Page_Down:
    case GDK_KEY_Page_Up: {
        int step = e->keyval == GDK_KEY_Down || e->keyval == GDK_KEY_Up ? 1 : PAGE;
        int sign = e->keyval == GDK_KEY_Down || e->keyval == GDK_KEY_Page_Down ? 1 : -1;
        if (grid)
            move_grid (l, sign * (step == 1 ? 1 : 4) * glyph_grid_columns (l->glyph_grid));
        else
            move_selection (l, target, sign * step);
        return TRUE;
    }
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter:
    case GDK_KEY_ISO_Enter: {
        Item *item = selected_item (l);
        if (item == NULL)
            return TRUE;
        if (panel) {
            GtkListBoxRow *row = gtk_list_box_get_selected_row (GTK_LIST_BOX (l->actions_list));
            if (row != NULL)
                run_action (l, item, row_action (row));
        } else {
            run_index (l, item, ctrl ? 1 : 0);
        }
        return TRUE;
    }
    default:
        break;
    }

    if (lower == GDK_KEY_v && mods == (GDK_CONTROL_MASK | GDK_SHIFT_MASK) && l->scope != l->clipboard_provider) {
        open_clipboard (l);
        return TRUE;
    }

    if (lower == GDK_KEY_f && !panel && (ctrl || mods == (GDK_CONTROL_MASK | GDK_SHIFT_MASK))
        && filter_count (l->scope) > 0) {
        cycle_filter (l, ctrl ? 1 : -1);
        return TRUE;
    }

    if (ctrl) {
        switch (lower) {
        case GDK_KEY_k:
            toggle_actions (l);
            return TRUE;
        case GDK_KEY_n:
        case GDK_KEY_j:
            if (grid)
                move_grid (l, 1);
            else
                move_selection (l, target, 1);
            return TRUE;
        case GDK_KEY_p:
            if (grid)
                move_grid (l, -1);
            else
                move_selection (l, target, -1);
            return TRUE;
        default:
            break;
        }
    }

    Item *item = selected_item (l);
    if (item != NULL && mods != 0) {
        for (guint i = 0; i < item->actions->len; i++) {
            Action *action = g_ptr_array_index (item->actions, i);
            if (action->key != 0 && action->key == lower && action->mods == mods) {
                run_action (l, item, action);
                return TRUE;
            }
        }
    }

    /* Typing goes back to the search. */
    if (panel)
        close_actions (l);
    return FALSE;
}

/* Clicks on the transparent margin around the frame close it. */
static gboolean
on_button (GtkWidget *window, GdkEventButton *e, Launcher *l)
{
    if (e->window != gtk_widget_get_window (window))
        return FALSE;
    GtkAllocation a;
    gtk_widget_get_allocation (l->frame, &a);
    if (e->x < a.x || e->y < a.y || e->x >= a.x + a.width || e->y >= a.y + a.height) {
        hide_launcher (l);
        return TRUE;
    }
    return FALSE;
}

/* A menu of the launcher's own (the filter dropdown, the search field's
 * context menu) takes the keyboard while it is open: the focus hasn't
 * left the launcher. */
static gboolean
own_menu_open (Launcher *l)
{
    GtkWidget *grab = gtk_grab_get_current ();
    if (grab == NULL || !GTK_IS_MENU (grab))
        return FALSE;
    GtkWidget *attached = gtk_menu_get_attach_widget (GTK_MENU (grab));
    return attached != NULL && gtk_widget_get_toplevel (attached) == l->window;
}

static gboolean
on_focus_out (GtkWidget *window, GdkEventFocus *e, Launcher *l)
{
    if (!l->layer_shell && !own_menu_open (l))
        hide_launcher (l);
    return FALSE;
}

static gboolean
on_delete (GtkWidget *window, GdkEvent *e, Launcher *l)
{
    hide_launcher (l);
    return TRUE;
}

/* ---- showing ---- */

/* A fifth of the way down the monitor, centred. */
static void
place (Launcher *l)
{
    GdkDisplay *display = gtk_widget_get_display (l->window);
    GdkMonitor *monitor = NULL;
    if (!l->layer_shell) {
        int x, y;
        gdk_device_get_position (gdk_seat_get_pointer (gdk_display_get_default_seat (display)), NULL, &x, &y);
        monitor = gdk_display_get_monitor_at_point (display, x, y);
    }
    if (monitor == NULL)
        monitor = gdk_display_get_primary_monitor (display);
    if (monitor == NULL)
        monitor = gdk_display_get_monitor (display, 0);
    GdkRectangle area;
    gdk_monitor_get_workarea (monitor, &area);
    GtkRequisition size;
    gtk_widget_get_preferred_size (l->window, NULL, &size);
    int top = area.height / 5 - (size.height - gtk_widget_get_allocated_height (l->frame)) / 2;
    if (l->layer_shell)
        gtk_layer_set_margin (GTK_WINDOW (l->window), GTK_LAYER_SHELL_EDGE_TOP, MAX (0, top));
    else
        gtk_window_move (GTK_WINDOW (l->window), area.x + (area.width - size.width) / 2,
                         area.y + MAX (0, area.height / 5 - 32));
}

static void
show_launcher (Launcher *l)
{
    if (look_is_stale (l))
        restyle (l);
    config_reload ();
    reload_providers (l);
    /* Start fresh, like Raycast after a while: root search, empty query. */
    close_form (l, FALSE);
    set_scope (l, NULL);
    clear_query (l);
    place (l);
    gtk_widget_show (l->window);
    gtk_window_present (GTK_WINDOW (l->window));
    gtk_widget_grab_focus (l->entry);
}

static void
hide_launcher (Launcher *l)
{
    close_actions (l);
    set_confirming (l, NULL);
    gtk_widget_hide (l->window);
}

void
launcher_window_toggle (GtkWidget *window)
{
    Launcher *l = launcher_of (window);
    if (gtk_widget_get_visible (window))
        hide_launcher (l);
    else
        show_launcher (l);
}

/* --run <id> (a hotkey): the item's main action, without the window
 * unless the action needs it. */
void
launcher_window_run_id (GtkWidget *window, const gchar *id)
{
    Launcher *l = launcher_of (window);
    Item *item = lookup (l, id);
    if (item == NULL || item->actions->len == 0) {
        g_warning ("--run: nothing has the id \"%s\"", id);
        if (item != NULL)
            item_unref (item);
        return;
    }
    Action *action = g_ptr_array_index (item->actions, 0);
    if (action->opens != NULL || action->complete != NULL || action->form != NULL) {
        show_launcher (l);
        run_action (l, item, action);
    } else if (action->confirm) {
        /* Shut down and friends still want their second Enter. */
        show_launcher (l);
        gchar *alias = config_alias_of (id);
        gtk_entry_set_text (GTK_ENTRY (l->entry), alias != NULL ? alias : item->title);
        g_free (alias);
    } else {
        GError *error = NULL;
        if (action_run (action, &error)) {
            if (item->remember)
                history_used (l->history, item->id);
        } else {
            g_warning ("%s: %s", action->title, error != NULL ? error->message : "failed");
            g_clear_error (&error);
        }
    }
    item_unref (item);
}

static void
launcher_free (Launcher *l)
{
    if (l->refresh_source != 0)
        g_source_remove (l->refresh_source);
    if (l->detail_source != 0)
        g_source_remove (l->detail_source);
    set_confirming (l, NULL);
    if (l->form != NULL)
        form_unref (l->form);
    g_ptr_array_unref (l->results);
    g_ptr_array_unref (l->form_entries);
    g_ptr_array_unref (l->providers);
    g_free (l->results_query);
    g_free (l);
}

/* A provider's results came later: show them if it's the open scope. */
static void
on_provider_changed (Provider *p, gpointer data)
{
    Launcher *l = data;
    if (l->scope == p && gtk_widget_get_visible (l->window))
        refresh_soon (l);
}

/* For history_prune (): whether an id still names something. Ids under a
 * provider's own history prefix (emoji) aren't items lookup () knows. */
static gboolean
still_there (const gchar *id, gpointer data)
{
    Launcher *l = data;
    for (guint p = 0; p < l->providers->len; p++) {
        const gchar *prefix = provider_history_prefix (g_ptr_array_index (l->providers, p));
        if (prefix != NULL && g_str_has_prefix (id, prefix))
            return TRUE;
    }
    Item *item = lookup (l, id);
    if (item == NULL)
        return FALSE;
    item_unref (item);
    return TRUE;
}

GtkWidget *
launcher_window_new (GtkApplication *app)
{
    Launcher *l = g_new0 (Launcher, 1);
    l->results = items_new ();
    l->results_query = g_strdup ("");
    l->form_entries = g_ptr_array_new ();
    l->providers = g_ptr_array_new ();
    l->history = history_new ();

    GtkWidget *window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    l->window = window;
    g_object_set_data_full (G_OBJECT (window), "launcher", l, (GDestroyNotify) launcher_free);
    gtk_window_set_application (GTK_WINDOW (window), app);
    gtk_window_set_title (GTK_WINDOW (window), "Launcher");
    gtk_window_set_decorated (GTK_WINDOW (window), FALSE);
    gtk_window_set_resizable (GTK_WINDOW (window), FALSE);
    gtk_window_set_skip_taskbar_hint (GTK_WINDOW (window), TRUE);
    gtk_window_set_skip_pager_hint (GTK_WINDOW (window), TRUE);
    gtk_window_set_type_hint (GTK_WINDOW (window), GDK_WINDOW_TYPE_HINT_DIALOG);
    gtk_window_set_keep_above (GTK_WINDOW (window), TRUE);
    add_class (window, "koi-launcher");

    l->layer_shell = gtk_layer_is_supported ();
    if (l->layer_shell) {
        GtkWindow *w = GTK_WINDOW (window);
        gtk_layer_init_for_window (w);
        gtk_layer_set_namespace (w, "koi-launcher");
        gtk_layer_set_layer (w, GTK_LAYER_SHELL_LAYER_OVERLAY);
        gtk_layer_set_keyboard_mode (w, GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
        gtk_layer_set_anchor (w, GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    }

    /* Order matters only for browsing: sections follow it. */
    g_ptr_array_add (l->providers, calculator_provider_new ());
    g_ptr_array_add (l->providers, shell_provider_new ());
    g_ptr_array_add (l->providers, web_provider_new ());
    g_ptr_array_add (l->providers, system_provider_new ());
    g_ptr_array_add (l->providers, emoji_provider_new (l->history));
    g_ptr_array_add (l->providers, quicklinks_provider_new ());
    l->clipboard_provider = clipboard_provider_new ();
    g_ptr_array_add (l->providers, l->clipboard_provider);
    g_ptr_array_add (l->providers, files_provider_new ());
    g_ptr_array_add (l->providers, notes_provider_new (app));
    g_ptr_array_add (l->providers, apps_provider_new ());
    for (guint p = 0; p < l->providers->len; p++) {
        Provider *provider = g_ptr_array_index (l->providers, p);
        provider->changed = on_provider_changed;
        provider->changed_data = l;
    }
    /* Uninstalled apps, deleted notes and quicklinks. */
    history_prune (l->history, still_there, l);

    build (l);

    /* Transparent around the rounded frame, if something composites;
     * picked again when a compositor starts or stops. */
    update_look (l);
    g_signal_connect (window, "realize", G_CALLBACK (on_realize), l);
    g_signal_connect (l->frame, "style-updated", G_CALLBACK (on_frame_style_updated), l);
    g_signal_connect (gtk_widget_get_screen (window), "composited-changed", G_CALLBACK (on_composited_changed), l);

    gtk_widget_add_events (window, GDK_BUTTON_PRESS_MASK);
    g_signal_connect (window, "key-press-event", G_CALLBACK (on_key), l);
    g_signal_connect (window, "button-press-event", G_CALLBACK (on_button), l);
    g_signal_connect (window, "focus-out-event", G_CALLBACK (on_focus_out), l);
    g_signal_connect (window, "delete-event", G_CALLBACK (on_delete), l);
    return window;
}
