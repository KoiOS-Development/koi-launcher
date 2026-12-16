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

/* Notes: quick Markdown notes, one file each in
 * $XDG_DATA_HOME/koi-launcher/notes/<n>.md. The first line is the
 * title. "Create Note" opens a small floating editor (NoteWindow) that
 * saves as you type; notes are found in root search and in "Search Notes". */
#include <stdlib.h>
#include <string.h>
#include <glib/gstdio.h>
#include "koi-launcher.h"

/* ---- one note (reference counted: items keep theirs across reloads) ---- */

typedef struct {
    gchar *path;
    gchar *text;
    gint64 mtime;
} Note;

static void
note_clear (gpointer data)
{
    Note *note = data;
    g_free (note->path);
    g_free (note->text);
}

static Note *
note_ref (Note *note)
{
    return g_rc_box_acquire (note);
}

static void
note_unref (gpointer note)
{
    g_rc_box_release_full (note, note_clear);
}

static gchar *
note_id (Note *note)
{
    gchar *name = g_path_get_basename (note->path);
    gchar *id = g_strconcat ("note:", name, NULL);
    g_free (name);
    return id;
}

/* A new string. */
gchar *
note_title_of (const gchar *text)
{
    gchar **lines = g_strsplit (text, "\n", -1);
    gchar *title = NULL;
    for (gchar **line = lines; *line != NULL && title == NULL; line++) {
        gchar *copy = g_strstrip (g_strdup (*line));
        gchar *t = copy;
        while (g_str_has_prefix (t, "#"))
            t++;
        t = g_strstrip (t);
        if (*t != '\0')
            title = g_utf8_strlen (t, -1) > 200 ? g_strndup (t, utf8_cut (t, 120) - t) : g_strdup (t);
        g_free (copy);
    }
    g_strfreev (lines);
    return title != NULL ? title : g_strdup ("Untitled Note");
}

static gchar *
note_title (Note *note)
{
    return note_title_of (note->text);
}

/* ---- the notes folder (a singleton) ---- */

typedef struct {
    gchar *dir;
    GPtrArray *notes;    /* of Note, owned */
    guint64 dir_mtime;
} NoteStore;

static NoteStore *note_store = NULL;

static void closed_elsewhere (const gchar *path);

static gint
by_mtime (gconstpointer pa, gconstpointer pb)
{
    const Note *a = *(Note *const *) pa, *b = *(Note *const *) pb;
    return a->mtime > b->mtime ? -1 : (a->mtime < b->mtime ? 1 : 0);
}

/* Each time the window opens: only if the folder changed (saving a
 * note replaces its file, which changes the folder too). */
static void
note_store_reload (NoteStore *self)
{
    guint64 mtime = 0;
    GFile *dir = g_file_new_for_path (self->dir);
    GFileInfo *info = g_file_query_info (dir, "time::modified,time::modified-usec", G_FILE_QUERY_INFO_NONE,
                                         NULL, NULL);
    if (info != NULL) {
        mtime = g_file_info_get_attribute_uint64 (info, "time::modified") * 1000000
            + g_file_info_get_attribute_uint32 (info, "time::modified-usec");
        g_object_unref (info);
    }
    if (mtime == self->dir_mtime) {
        g_object_unref (dir);
        return;
    }
    self->dir_mtime = mtime;
    g_ptr_array_unref (self->notes);
    self->notes = g_ptr_array_new_with_free_func (note_unref);
    GFileEnumerator *e = g_file_enumerate_children (dir, "standard::name,time::modified", G_FILE_QUERY_INFO_NONE,
                                                    NULL, NULL);
    /* NULL: no notes yet. */
    if (e != NULL) {
        while ((info = g_file_enumerator_next_file (e, NULL, NULL)) != NULL) {
            const gchar *name = g_file_info_get_name (info);
            if (!g_str_has_suffix (name, ".md")) {
                g_object_unref (info);
                continue;
            }
            Note *note = g_rc_box_new0 (Note);
            note->path = g_build_filename (self->dir, name, NULL);
            note->mtime = (gint64) g_file_info_get_attribute_uint64 (info, "time::modified");
            g_object_unref (info);
            if (!g_file_get_contents (note->path, &note->text, NULL, NULL)) {
                note_unref (note);
                continue;
            }
            make_valid_utf8 (&note->text);
            g_ptr_array_add (self->notes, note);
        }
        g_object_unref (e);
    }
    g_object_unref (dir);
    g_ptr_array_sort (self->notes, by_mtime);
}

static NoteStore *
note_store_get_default (void)
{
    if (note_store == NULL) {
        note_store = g_new0 (NoteStore, 1);
        note_store->dir = g_build_filename (g_get_user_data_dir (), "koi-launcher", "notes", NULL);
        note_store->notes = g_ptr_array_new_with_free_func (note_unref);
        note_store->dir_mtime = G_MAXUINT64;
        note_store_reload (note_store);
    }
    return note_store;
}

/* Not a new ref, or NULL. */
static Note *
note_store_find (NoteStore *self, const gchar *id)
{
    for (guint i = 0; i < self->notes->len; i++) {
        Note *note = g_ptr_array_index (self->notes, i);
        gchar *note_id_ = note_id (note);
        gboolean same = strcmp (note_id_, id) == 0;
        g_free (note_id_);
        if (same)
            return note;
    }
    return NULL;
}

/* A path for a new note (not written until it has text). */
static gchar *
note_store_new_path (NoteStore *self)
{
    for (int n = (int) (g_get_real_time () / 1000000); ; n++) {
        gchar *name = g_strdup_printf ("%d.md", n);
        gchar *path = g_build_filename (self->dir, name, NULL);
        g_free (name);
        if (!g_file_test (path, G_FILE_TEST_EXISTS))
            return path;
        g_free (path);
    }
}

static void
note_store_save (NoteStore *self, const gchar *path, const gchar *text)
{
    gchar *stripped = g_strstrip (g_strdup (text));
    if (*stripped == '\0') {
        g_unlink (path);
    } else {
        GError *error = NULL;
        g_mkdir_with_parents (self->dir, 0700);
        if (!g_file_set_contents (path, text, -1, &error)) {
            g_warning ("can't save note %s: %s", path, error->message);
            g_error_free (error);
        }
    }
    g_free (stripped);
}

static void
note_store_remove (NoteStore *self, Note *note)
{
    g_unlink (note->path);
    closed_elsewhere (note->path);
    note_store_reload (self);
}

/* ---- NoteWindow ---- */

/* A floating editor for one note. Saves half a second after typing
 * stops, and on close; an emptied note is deleted. Light Markdown
 * styling: headings, **bold**, *italic*, `code`, list markers, [ ] boxes.
 *
 *   window.koi-note
 *     headerbar (title = the note's first line; buttons: new, delete)
 *     scrolledwindow > textview.note
 *
 * The struct lives as long as its window (freed with it). */
typedef struct {
    GtkWidget *window;
    gchar *note_path;    /* "" once deleted: nothing more to save */
    GtkTextView *view;
    GtkHeaderBar *header;
    guint save_timer;
    gboolean highlighting;
} NoteWindow;

/* Open note windows (not refs: each removes itself when destroyed). */
static GPtrArray *windows = NULL;

static void note_window_new (GtkApplication *app, const gchar *path);

/* The note's window if it's open, else a new one. path NULL: a new note. */
static void
show_note (GtkApplication *app, const gchar *path)
{
    if (windows == NULL)
        windows = g_ptr_array_new ();
    if (path != NULL) {
        for (guint i = 0; i < windows->len; i++) {
            NoteWindow *w = g_ptr_array_index (windows, i);
            if (strcmp (w->note_path, path) == 0) {
                gtk_window_present (GTK_WINDOW (w->window));
                return;
            }
        }
    }
    if (path != NULL) {
        note_window_new (app, path);
    } else {
        gchar *new_path = note_store_new_path (note_store_get_default ());
        note_window_new (app, new_path);
        g_free (new_path);
    }
}

/* Deleted from the launcher: close without saving it back. */
static void
closed_elsewhere (const gchar *path)
{
    if (windows == NULL)
        return;
    for (guint i = 0; i < windows->len; i++) {
        NoteWindow *w = g_ptr_array_index (windows, i);
        if (strcmp (w->note_path, path) == 0) {
            g_free (w->note_path);
            w->note_path = g_strdup ("");
            gtk_widget_destroy (w->window);
            return;
        }
    }
}

static gchar *
buffer_text (GtkTextBuffer *buffer)
{
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds (buffer, &start, &end);
    return gtk_text_buffer_get_text (buffer, &start, &end, FALSE);
}

static GRegex *
regex (GRegex **cache, const gchar *pattern)
{
    if (*cache == NULL)
        *cache = g_regex_new (pattern, 0, 0, NULL);
    return *cache;
}

static GRegex *list_item_re, *list_marker_re, *bold_re, *italic_re, *code_re;

/* a with every "from" replaced by "to" (a new string). */
static gchar *
replace (const gchar *a, const gchar *from, const gchar *to)
{
    gchar **parts = g_strsplit (a, from, -1);
    gchar *result = g_strjoinv (to, parts);
    g_strfreev (parts);
    return result;
}

static gboolean
continue_list (NoteWindow *self)
{
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    GtkTextIter cursor, start;
    gtk_text_buffer_get_iter_at_mark (buffer, &cursor, gtk_text_buffer_get_insert (buffer));
    start = cursor;
    gtk_text_iter_set_line_offset (&start, 0);
    gchar *line = gtk_text_buffer_get_text (buffer, &start, &cursor, FALSE);
    GMatchInfo *m;
    if (!g_regex_match (regex (&list_item_re, "^(\\s*)([-*+] \\[[ xX]\\] |[-*+] |(\\d+)\\. )"), line, 0, &m)) {
        g_match_info_free (m);
        g_free (line);
        return FALSE;
    }
    gchar *marker = g_match_info_fetch (m, 0);
    /* Enter on an empty item ends the list. */
    if (strcmp (line, marker) == 0) {
        gtk_text_buffer_delete (buffer, &start, &cursor);
        g_free (marker);
        g_match_info_free (m);
        g_free (line);
        return TRUE;
    }
    gchar *number = g_match_info_fetch (m, 3);
    if (number != NULL && *number != '\0') {
        gchar *indent = g_match_info_fetch (m, 1);
        g_free (marker);
        marker = g_strdup_printf ("%s%d. ", indent, atoi (number) + 1);
        g_free (indent);
    } else if (strchr (marker, '[') != NULL) {
        gchar *unchecked = replace (marker, "[x]", "[ ]");
        g_free (marker);
        marker = replace (unchecked, "[X]", "[ ]");
        g_free (unchecked);
    }
    gchar *insert = g_strconcat ("\n", marker, NULL);
    gtk_text_buffer_insert_at_cursor (buffer, insert, -1);
    gtk_text_view_scroll_mark_onscreen (self->view, gtk_text_buffer_get_insert (buffer));
    g_free (insert);
    g_free (number);
    g_free (marker);
    g_match_info_free (m);
    g_free (line);
    return TRUE;
}

static gboolean
on_key (GtkWidget *widget, GdkEventKey *e, gpointer data)
{
    NoteWindow *self = data;
    GdkModifierType mods = e->state & gtk_accelerator_get_default_mod_mask ();
    if (e->keyval == GDK_KEY_Escape && mods == 0) {
        gtk_widget_destroy (self->window);
        return TRUE;
    }
    if (mods == GDK_CONTROL_MASK) {
        switch (gdk_keyval_to_lower (e->keyval)) {
        case GDK_KEY_w:
            gtk_widget_destroy (self->window);
            return TRUE;
        case GDK_KEY_n:
            show_note (gtk_window_get_application (GTK_WINDOW (self->window)), NULL);
            return TRUE;
        }
    }
    /* Enter on a list line continues the list. */
    if ((e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_KP_Enter) && mods == 0)
        return continue_list (self);
    return FALSE;
}

static void
update_title (NoteWindow *self)
{
    gchar *text = buffer_text (gtk_text_view_get_buffer (self->view));
    gchar *title = note_title_of (text);
    gtk_header_bar_set_title (self->header, title);
    gtk_window_set_title (GTK_WINDOW (self->window), title);
    g_free (title);
    g_free (text);
}

static void
save (NoteWindow *self)
{
    if (strcmp (self->note_path, "") == 0)
        return;
    gchar *text = buffer_text (gtk_text_view_get_buffer (self->view));
    note_store_save (note_store_get_default (), self->note_path, text);
    g_free (text);
}

static void
delete_note (GtkButton *button, gpointer data)
{
    NoteWindow *self = data;
    g_unlink (self->note_path);
    g_free (self->note_path);
    self->note_path = g_strdup ("");
    gtk_widget_destroy (self->window);
}

static void
add_note (GtkButton *button, gpointer data)
{
    NoteWindow *self = data;
    show_note (gtk_window_get_application (GTK_WINDOW (self->window)), NULL);
}

static void
tag_chars (NoteWindow *self, int n, int s, int e, const gchar *tag)
{
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    GtkTextIter start, end;
    gtk_text_buffer_get_iter_at_line_offset (buffer, &start, n, s);
    gtk_text_buffer_get_iter_at_line_offset (buffer, &end, n, e);
    gtk_text_buffer_apply_tag_by_name (buffer, tag, &start, &end);
}

/* Byte offsets in the line (from GRegex) to buffer positions. */
static void
tag_bytes (NoteWindow *self, int n, const gchar *line, int s, int e, const gchar *tag)
{
    tag_chars (self, n, (int) g_utf8_strlen (line, s), (int) g_utf8_strlen (line, e), tag);
}

static void
tag_line (NoteWindow *self, int n, const gchar *tag)
{
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    GtkTextIter start, end;
    gtk_text_buffer_get_iter_at_line (buffer, &start, n);
    end = start;
    gtk_text_iter_forward_to_line_end (&end);
    gtk_text_buffer_apply_tag_by_name (buffer, tag, &start, &end);
}

/* marker: length of the ** or ` around the match, shown dimmed. */
static void
tag_pattern (NoteWindow *self, int n, const gchar *line, GRegex *re, const gchar *tag, int marker)
{
    GMatchInfo *m;
    if (g_regex_match (re, line, 0, &m)) {
        do {
            int s, e;
            g_match_info_fetch_pos (m, 0, &s, &e);
            tag_bytes (self, n, line, s, e, tag);
            tag_bytes (self, n, line, s, s + marker, "mark");
            tag_bytes (self, n, line, e - marker, e, "mark");
        } while (g_match_info_next (m, NULL));
    }
    g_match_info_free (m);
}

/* Restyle the whole note: they're short. */
static void
highlight (NoteWindow *self)
{
    if (self->highlighting)
        return;
    self->highlighting = TRUE;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds (buffer, &start, &end);
    gtk_text_buffer_remove_all_tags (buffer, &start, &end);
    gchar *text = buffer_text (buffer);
    gchar **lines = g_strsplit (text, "\n", -1);
    for (int n = 0; lines[n] != NULL; n++) {
        const gchar *line = lines[n];
        if (g_str_has_prefix (line, "# ")) {
            tag_line (self, n, "h1");
            tag_chars (self, n, 0, 2, "mark");
        } else if (g_str_has_prefix (line, "## ")) {
            tag_line (self, n, "h2");
            tag_chars (self, n, 0, 3, "mark");
        } else if (g_str_has_prefix (line, "### ")) {
            tag_line (self, n, "h3");
            tag_chars (self, n, 0, 4, "mark");
        }
        GMatchInfo *m;
        if (g_regex_match (regex (&list_marker_re, "^\\s*([-*+] \\[[ xX]\\]|[-*+]|\\d+\\.) "), line, 0, &m)) {
            int s, e;
            g_match_info_fetch_pos (m, 1, &s, &e);
            tag_bytes (self, n, line, s, e, "mark");
            gchar *marker = g_match_info_fetch (m, 1);
            gchar *lower = g_utf8_strdown (marker, -1);
            if (strstr (lower, "[x]") != NULL)
                tag_bytes (self, n, line, e, (int) strlen (line), "done");
            g_free (lower);
            g_free (marker);
        }
        g_match_info_free (m);
        tag_pattern (self, n, line, regex (&bold_re, "\\*\\*[^*]+\\*\\*"), "bold", 2);
        tag_pattern (self, n, line,
                     regex (&italic_re, "(?<![*\\w])\\*[^*\\s][^*]*\\*(?!\\*)|(?<!\\w)_[^_\\s][^_]*_(?!\\w)"),
                     "italic", 1);
        tag_pattern (self, n, line, regex (&code_re, "`[^`]+`"), "code", 1);
    }
    g_strfreev (lines);
    g_free (text);
    self->highlighting = FALSE;
}

static gboolean
save_now (gpointer data)
{
    NoteWindow *self = data;
    self->save_timer = 0;
    save (self);
    return G_SOURCE_REMOVE;
}

static void
buffer_changed (GtkTextBuffer *buffer, gpointer data)
{
    NoteWindow *self = data;
    highlight (self);
    update_title (self);
    if (self->save_timer != 0)
        g_source_remove (self->save_timer);
    self->save_timer = g_timeout_add (500, save_now, self);
}

static void
window_destroyed (GtkWidget *widget, gpointer data)
{
    NoteWindow *self = data;
    /* Saved right here; a pending save would run after the text view is
     * gone (and read an empty buffer). */
    if (self->save_timer != 0) {
        g_source_remove (self->save_timer);
        self->save_timer = 0;
    }
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    g_signal_handlers_disconnect_by_data (buffer, self);
    /* Only if edited: opening and closing a note leaves its file alone. */
    if (gtk_text_buffer_get_modified (buffer))
        save (self);
    g_ptr_array_remove (windows, self);
}

static void
note_window_free (gpointer data)
{
    NoteWindow *self = data;
    g_free (self->note_path);
    g_free (self);
}

static void
note_window_new (GtkApplication *app, const gchar *path)
{
    NoteWindow *self = g_new0 (NoteWindow, 1);
    self->window = g_object_new (GTK_TYPE_WINDOW, "application", app, "type", GTK_WINDOW_TOPLEVEL, NULL);
    g_object_set_data_full (G_OBJECT (self->window), "koi-note-window", self, note_window_free);
    GtkWindow *window = GTK_WINDOW (self->window);
    self->note_path = g_strdup (path);
    gtk_style_context_add_class (gtk_widget_get_style_context (self->window), "koi-note");
    gtk_window_set_default_size (window, 460, 520);
    gtk_window_set_keep_above (window, TRUE);
    gtk_window_set_type_hint (window, GDK_WINDOW_TYPE_HINT_DIALOG);
    gtk_window_set_icon_name (window, "accessories-text-editor");

    self->header = GTK_HEADER_BAR (gtk_header_bar_new ());
    gtk_header_bar_set_show_close_button (self->header, TRUE);
    GtkWidget *add_button = gtk_button_new_from_icon_name ("list-add-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text (add_button, "New Note (Ctrl+N)");
    g_signal_connect (add_button, "clicked", G_CALLBACK (add_note), self);
    gtk_header_bar_pack_start (self->header, add_button);
    GtkWidget *delete_button = gtk_button_new_from_icon_name ("user-trash-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_tooltip_text (delete_button, "Delete Note");
    g_signal_connect (delete_button, "clicked", G_CALLBACK (delete_note), self);
    gtk_header_bar_pack_end (self->header, delete_button);
    gtk_window_set_titlebar (window, GTK_WIDGET (self->header));

    self->view = GTK_TEXT_VIEW (gtk_text_view_new ());
    gtk_text_view_set_wrap_mode (self->view, GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin (self->view, 20);
    gtk_text_view_set_right_margin (self->view, 20);
    gtk_text_view_set_top_margin (self->view, 16);
    gtk_text_view_set_bottom_margin (self->view, 16);
    gtk_text_view_set_pixels_below_lines (self->view, 2);
    gtk_style_context_add_class (gtk_widget_get_style_context (GTK_WIDGET (self->view)), "note");
    GtkTextBuffer *buffer = gtk_text_view_get_buffer (self->view);
    GdkRGBA grey = { 0.5, 0.5, 0.5, 0.9 };
    gtk_text_buffer_create_tag (buffer, "h1", "scale", 1.6, "weight", PANGO_WEIGHT_BOLD, "pixels-below-lines", 6, NULL);
    gtk_text_buffer_create_tag (buffer, "h2", "scale", 1.3, "weight", PANGO_WEIGHT_BOLD, "pixels-below-lines", 4, NULL);
    gtk_text_buffer_create_tag (buffer, "h3", "scale", 1.1, "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_create_tag (buffer, "bold", "weight", PANGO_WEIGHT_BOLD, NULL);
    gtk_text_buffer_create_tag (buffer, "italic", "style", PANGO_STYLE_ITALIC, NULL);
    gtk_text_buffer_create_tag (buffer, "code", "family", "monospace", NULL);
    gtk_text_buffer_create_tag (buffer, "mark", "foreground-rgba", &grey, NULL);
    gtk_text_buffer_create_tag (buffer, "done", "strikethrough", TRUE, "foreground-rgba", &grey, NULL);

    /* A new note has no file yet (and a failed read leaves NULL). */
    gchar *text = NULL;
    g_file_get_contents (self->note_path, &text, NULL, NULL);
    if (text != NULL)
        make_valid_utf8 (&text);
    gtk_text_buffer_set_text (buffer, text != NULL ? text : "", -1);
    g_free (text);
    highlight (self);
    update_title (self);
    gtk_text_buffer_set_modified (buffer, FALSE);
    g_signal_connect (buffer, "changed", G_CALLBACK (buffer_changed), self);

    GtkWidget *scroller = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add (GTK_CONTAINER (scroller), GTK_WIDGET (self->view));
    gtk_container_add (GTK_CONTAINER (window), scroller);

    g_signal_connect (window, "key-press-event", G_CALLBACK (on_key), self);
    g_signal_connect (window, "destroy", G_CALLBACK (window_destroyed), self);
    gtk_widget_grab_focus (GTK_WIDGET (self->view));
    GtkTextIter end;
    gtk_text_buffer_get_end_iter (buffer, &end);
    gtk_text_buffer_place_cursor (buffer, &end);

    g_ptr_array_add (windows, self);
    gtk_widget_show_all (self->window);
    gtk_window_present (window);
}

/* ---- the provider ---- */

typedef struct {
    Provider parent;
    NoteStore *store;
    GtkApplication *app;   /* a ref */
} NotesProvider;

static void
notes_reload (Provider *p)
{
    note_store_reload (((NotesProvider *) p)->store);
}

static const gchar *
notes_scope_title (Provider *p)
{
    return "Notes";
}

static const gchar *
notes_scope_placeholder (Provider *p)
{
    return "Search notes…";
}

static gboolean
notes_detail_view (Provider *p)
{
    return TRUE;
}

/* data: the GtkApplication. */
static gboolean
create_note (gpointer data, GError **error)
{
    show_note (data, NULL);
    return TRUE;
}

static Item *
create_item (NotesProvider *self)
{
    Item *item = item_new ("command:note-create", "Create Note");
    const gchar *names[] = { "document-new", "accessories-text-editor" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    item_add (item, action_new ("Create Note", create_note, self->app, NULL));
    return item;
}

static Item *
search_item (NotesProvider *self)
{
    Item *item = item_new ("command:notes", "Search Notes");
    const gchar *names[] = { "accessories-text-editor", "text-editor" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    item_add (item, action_opening ("Search Notes", (Provider *) self));
    return item;
}

/* data: the Note. */
static GtkWidget *
detail (gpointer data)
{
    Note *note = data;
    GtkWidget *d = detail_view_new ();
    detail_view_set_text (d, note->text, FALSE);
    gchar *characters = g_strdup_printf ("%i", (int) g_utf8_strlen (note->text, -1));
    detail_view_add_row (d, "Characters", characters, NULL);
    g_free (characters);
    int words = 0;
    gchar **parts = g_strsplit_set (note->text, " \t\n", -1);
    for (gchar **w = parts; *w != NULL; w++)
        if (**w != '\0')
            words++;
    g_strfreev (parts);
    gchar *count = g_strdup_printf ("%i", words);
    detail_view_add_row (d, "Words", count, NULL);
    g_free (count);
    gchar *modified = friendly_time (note->mtime);
    detail_view_add_row (d, "Modified", modified, NULL);
    g_free (modified);
    gtk_widget_show_all (d);
    return d;
}

typedef struct {
    GtkApplication *app;
    Note *note;
} NoteAction;

static void
note_action_free (gpointer data)
{
    NoteAction *a = data;
    note_unref (a->note);
    g_free (a);
}

static gboolean
open_note (gpointer data, GError **error)
{
    NoteAction *a = data;
    show_note (a->app, a->note->path);
    return TRUE;
}

static gboolean
copy_note (gpointer data, GError **error)
{
    Note *note = data;
    copy_text (note->text);
    return TRUE;
}

static gboolean
delete_note_action (gpointer data, GError **error)
{
    note_store_remove (note_store_get_default (), data);
    return TRUE;
}

static Item *
note_item (NotesProvider *self, Note *note)
{
    gchar *id = note_id (note);
    gchar *title = note_title (note);
    Item *item = item_new (id, title);
    g_free (title);
    g_free (id);
    const gchar *names[] = { "text-x-generic-symbolic", "text-x-generic" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Note");
    item_set (&item->section, "Notes");
    item->customizable = TRUE;
    item_set_detail (item, detail, note_ref (note), note_unref);
    NoteAction *open = g_new0 (NoteAction, 1);
    open->app = self->app;
    open->note = note_ref (note);
    item_add (item, action_new ("Open Note", open_note, open, note_action_free));
    item_add (item, action_new ("Copy Note Text", copy_note, note_ref (note), note_unref));
    action_with_shortcut (item_add (item, action_new ("Create Note", create_note, self->app, NULL)),
                          GDK_KEY_n, GDK_CONTROL_MASK);
    action_with_shortcut (action_confirmed (action_staying_open (
                              item_add (item, action_new ("Delete Note", delete_note_action, note_ref (note),
                                                          note_unref)))),
                          GDK_KEY_x, GDK_CONTROL_MASK);
    return item;
}

/* Takes item: adds it if the query matches its title or a keyword. */
static void
add_command (GPtrArray *results, Item *item, const gchar *query, const gchar *const *keywords)
{
    double score = fuzzy_score (query, item->title);
    for (; *keywords != NULL; keywords++) {
        double word = 0.8 * fuzzy_score (query, *keywords);
        score = MAX (score, word);
    }
    if (score > 0) {
        item->score = score;
        g_ptr_array_add (results, item);
    } else {
        item_unref (item);
    }
}

static void
notes_search (Provider *p, const gchar *query, GPtrArray *results)
{
    NotesProvider *self = (NotesProvider *) p;
    static const gchar *const create_words[] = { "new note", "write", "jot", NULL };
    static const gchar *const search_words[] = { "notes", NULL };
    add_command (results, create_item (self), query, create_words);
    add_command (results, search_item (self), query, search_words);
    gchar *q = g_utf8_casefold (query, -1);
    for (guint i = 0; i < self->store->notes->len; i++) {
        Note *note = g_ptr_array_index (self->store->notes, i);
        gchar *title = note_title (note);
        gchar *folded = g_utf8_casefold (title, -1);
        double score = fuzzy_score_folded (q, folded);
        g_free (folded);
        g_free (title);
        if (score > 0) {
            Item *item = note_item (self, note);
            item->score = score;
            g_ptr_array_add (results, item);
        }
    }
    g_free (q);
}

static Item *
notes_lookup (Provider *p, const gchar *id)
{
    NotesProvider *self = (NotesProvider *) p;
    if (strcmp (id, "command:note-create") == 0)
        return create_item (self);
    if (strcmp (id, "command:notes") == 0)
        return search_item (self);
    if (g_str_has_prefix (id, "note:")) {
        Note *note = note_store_find (self->store, id);
        return note != NULL ? note_item (self, note) : NULL;
    }
    return NULL;
}

/* In the scope, the whole text counts, newest first. */
static void
notes_search_scope (Provider *p, const gchar *query, GPtrArray *results)
{
    NotesProvider *self = (NotesProvider *) p;
    gchar *folded_query = g_utf8_casefold (query, -1);
    gchar **words = g_strsplit_set (folded_query, " \t", -1);
    for (guint i = 0; i < self->store->notes->len; i++) {
        Note *note = g_ptr_array_index (self->store->notes, i);
        gchar *folded = g_utf8_casefold (note->text, -1);
        gboolean match = TRUE;
        for (gchar **w = words; *w != NULL; w++)
            if (**w != '\0' && strstr (folded, *w) == NULL)
                match = FALSE;
        g_free (folded);
        if (!match)
            continue;
        Item *item = note_item (self, note);
        item_set (&item->section, date_section (note->mtime));
        g_ptr_array_add (results, item);
    }
    if (strcmp (query, "") == 0 && results->len == 0)
        g_ptr_array_add (results, create_item (self));
    g_strfreev (words);
    g_free (folded_query);
}

static void
notes_browse_scope (Provider *p, GPtrArray *results)
{
    notes_search_scope (p, "", results);
}

static const ProviderClass notes_class = {
    .search = notes_search,
    .lookup = notes_lookup,
    .reload = notes_reload,
    .scope_title = notes_scope_title,
    .scope_placeholder = notes_scope_placeholder,
    .search_scope = notes_search_scope,
    .browse_scope = notes_browse_scope,
    .detail_view = notes_detail_view,
};

Provider *
notes_provider_new (GtkApplication *app)
{
    NotesProvider *self = g_new0 (NotesProvider, 1);
    self->parent.klass = &notes_class;
    self->app = g_object_ref (app);
    self->store = note_store_get_default ();
    return (Provider *) self;
}
