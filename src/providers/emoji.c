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

/* Emoji & Symbols. Emoji come from GTK's own data (the emoji chooser's
 * /org/gtk/libgtk/emoji/<lang>.data, already in memory), symbols from
 * data/symbols.tsv (generated from the Unicode Character Database; its
 * generator is to come into this repo, see issue #15).
 *
 * Root search has a "Search Emoji & Symbols" command that opens this as a
 * grid; ":name" in root search lists matching emoji directly. */
#include <string.h>
#include "koi-launcher.h"

typedef struct {
    gchar *text;
    gchar *name;
    gchar *keywords;
    gchar *kind;   /* "Emoji" or a symbol block */
    /* g_utf8_casefold ()ed once, for matching */
    gchar *folded_name;
    gchar *folded_keywords;
} Glyph;

typedef struct {
    Provider parent;
    GPtrArray *glyphs;     /* of Glyph, NULL until loaded */
    GHashTable *by_text;   /* text → Glyph (owned by glyphs) */
    History *history;
    gboolean paste_works;
} EmojiProvider;

static const gchar *
emoji_scope_title (Provider *p)
{
    return "Emoji & Symbols";
}

static const gchar *
emoji_scope_placeholder (Provider *p)
{
    return "Search emoji and symbols…";
}

static gboolean
emoji_grid (Provider *p)
{
    return TRUE;
}

static const gchar *
emoji_history_prefix (Provider *p)
{
    return "emoji:";
}

static void
add (EmojiProvider *self, Glyph *g)
{
    g->folded_name = g_utf8_casefold (g->name, -1);
    g->folded_keywords = g_utf8_casefold (g->keywords, -1);
    g_ptr_array_add (self->glyphs, g);
    g_hash_table_insert (self->by_text, g->text, g);
}

static void
load_gtk_emoji (EmojiProvider *self)
{
    GBytes *bytes = NULL;
    const gchar *const *languages = g_get_language_names ();
    for (int i = 0; languages[i] != NULL; i++) {
        gchar *path = g_strdup_printf ("/org/gtk/libgtk/emoji/%s.data", languages[i]);
        bytes = g_resources_lookup_data (path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
        g_free (path);
        if (bytes != NULL)
            break;
    }
    if (bytes == NULL) {
        GError *error = NULL;
        bytes = g_resources_lookup_data ("/org/gtk/libgtk/emoji/en.data", G_RESOURCE_LOOKUP_FLAGS_NONE,
                                         &error);
        if (bytes == NULL) {
            g_warning ("no emoji data in GTK: %s", error->message);
            g_error_free (error);
            return;
        }
    }
    /* a(auss): code points, name, keyword. A 0 code point marks
     * where a skin tone could go. */
    GVariant *data = g_variant_ref_sink (g_variant_new_from_bytes (G_VARIANT_TYPE ("a(auss)"), bytes, TRUE));
    GVariantIter iter;
    g_variant_iter_init (&iter, data);
    GVariant *entry;
    while ((entry = g_variant_iter_next_value (&iter)) != NULL) {
        GVariant *points = g_variant_get_child_value (entry, 0);
        GString *text = g_string_new (NULL);
        for (gsize i = 0; i < g_variant_n_children (points); i++) {
            GVariant *point = g_variant_get_child_value (points, i);
            guint32 c = g_variant_get_uint32 (point);
            g_variant_unref (point);
            if (c != 0)
                g_string_append_unichar (text, c);
        }
        g_variant_unref (points);
        Glyph *g = g_new0 (Glyph, 1);
        g->text = g_string_free (text, FALSE);
        GVariant *name = g_variant_get_child_value (entry, 1);
        GVariant *keywords = g_variant_get_child_value (entry, 2);
        g->name = g_variant_dup_string (name, NULL);
        g->keywords = g_variant_dup_string (keywords, NULL);
        g_variant_unref (name);
        g_variant_unref (keywords);
        g->kind = g_strdup ("Emoji");
        add (self, g);
        g_variant_unref (entry);
    }
    g_variant_unref (data);
    g_bytes_unref (bytes);
}

static void
load_symbols (EmojiProvider *self)
{
    GError *error = NULL;
    GBytes *bytes = g_resources_lookup_data ("/org/koi/launcher/symbols.tsv", G_RESOURCE_LOOKUP_FLAGS_NONE,
                                             &error);
    if (bytes == NULL) {
        g_warning ("symbols: %s", error->message);
        g_error_free (error);
        return;
    }
    gsize size;
    const gchar *contents = g_bytes_get_data (bytes, &size);
    gchar *text = g_strndup (contents, size);
    gchar **lines = g_strsplit (text, "\n", 0);
    for (int i = 0; lines[i] != NULL; i++) {
        const gchar *line = lines[i];
        if (*line == '\0' || g_str_has_prefix (line, "#"))
            continue;
        gchar **parts = g_strsplit (line, "\t", 0);
        if (g_strv_length (parts) < 3 || g_hash_table_contains (self->by_text, parts[0])) {
            g_strfreev (parts);
            continue;
        }
        Glyph *g = g_new0 (Glyph, 1);
        g->text = g_strdup (parts[0]);
        g->name = g_strdup (parts[1]);
        g->keywords = g_strdup ("");
        g->kind = g_strdup (parts[2]);
        add (self, g);
        g_strfreev (parts);
    }
    g_strfreev (lines);
    g_free (text);
    g_bytes_unref (bytes);
}

/* Loaded on first use: a few thousand entries. */
static void
load (EmojiProvider *self)
{
    if (self->glyphs != NULL)
        return;
    self->glyphs = g_ptr_array_new ();
    load_gtk_emoji (self);
    load_symbols (self);
}

/* ---- actions ---- */

static gboolean
copy_func (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

static gboolean
paste_func (gpointer data, GError **error)
{
    copy_text (data);
    paste_soon ();
    return TRUE;
}

static gchar *
code_points (const gchar *text)
{
    GString *parts = g_string_new (NULL);
    for (const gchar *s = text; *s != '\0'; s = g_utf8_next_char (s)) {
        if (parts->len > 0)
            g_string_append_c (parts, ' ');
        g_string_append_printf (parts, "U+%04X", (guint) g_utf8_get_char (s));
    }
    return g_string_free (parts, FALSE);
}

static gboolean
copy_code_points (gpointer data, GError **error)
{
    gchar *points = code_points (data);
    copy_text (points);
    g_free (points);
    return TRUE;
}

static Item *
command_item (EmojiProvider *self)
{
    Item *item = item_new ("command:emoji", "Search Emoji & Symbols");
    const gchar *names[] = { "face-smile", "face-smile-symbolic", "emoji-people-symbolic" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    item_add (item, action_opening ("Search Emoji & Symbols", &self->parent));
    return item;
}

static Item *
make_item (EmojiProvider *self, Glyph *g)
{
    /* The name with its first byte in upper case. */
    gchar *first = g_strndup (g->name, 1);
    gchar *upper = g_utf8_strup (first, -1);
    gchar *name = g_strconcat (upper, *g->name != '\0' ? g->name + 1 : "", NULL);
    g_free (first);
    g_free (upper);
    gchar *id = g_strconcat ("emoji:", g->text, NULL);
    Item *item = item_new (id, name);
    g_free (id);
    item_set (&item->glyph, g->text);
    item_set (&item->subtitle, *g->keywords != '\0' ? g->keywords : NULL);
    item_set (&item->accessory, g->kind);
    item_set (&item->section, g->kind);
    item->customizable = FALSE;
    item_add (item, action_new ("Copy to Clipboard", copy_func, g_strdup (g->text), g_free));
    if (self->paste_works)
        item_add (item, action_new ("Paste to Active App", paste_func, g_strdup (g->text), g_free));
    item_add (item, action_new ("Copy Name", copy_func, name, g_free));
    item_add (item, action_new ("Copy Code Point", copy_code_points, g_strdup (g->text), g_free));
    return item;
}

/* Highest score first. */
static gint
by_score (gconstpointer a, gconstpointer b)
{
    const Item *x = *(Item *const *) a;
    const Item *y = *(Item *const *) b;
    return x->score > y->score ? -1 : (x->score < y->score ? 1 : 0);
}

static void
match (EmojiProvider *self, const gchar *query, GPtrArray *results)
{
    load (self);
    gchar *q = g_utf8_casefold (query, -1);
    for (guint i = 0; i < self->glyphs->len; i++) {
        Glyph *g = g_ptr_array_index (self->glyphs, i);
        double s = fuzzy_score_folded (q, g->folded_name);
        if (*g->folded_keywords != '\0')
            s = MAX (s, 0.9 * fuzzy_score_folded (q, g->folded_keywords));
        /* Subsequence matches are noise among thousands of names. */
        if (s >= 0.6) {
            Item *item = make_item (self, g);
            item->score = s + 0.1 * history_boost (self->history, item->id);
            g_ptr_array_add (results, item);
        }
    }
    g_free (q);
    g_ptr_array_sort (results, by_score);
    if (results->len > 400)
        g_ptr_array_remove_range (results, 400, results->len - 400);
}

/* ---- Provider ---- */

/* Inside the scope: everything matching. In root search: the command,
 * and emoji only after ":". */
static void
emoji_search (Provider *p, const gchar *query, GPtrArray *results)
{
    EmojiProvider *self = (EmojiProvider *) p;
    if (g_str_has_prefix (query, ":")) {
        gchar *q = g_strstrip (g_strdup (query + 1));
        if (*q == '\0') {
            g_free (q);
            return;
        }
        GPtrArray *matches = items_new ();
        match (self, q, matches);
        g_free (q);
        for (guint i = 0; i < matches->len && i < 8; i++) {
            Item *item = g_ptr_array_index (matches, i);
            item->group = GROUP_TOP;
            item_set (&item->section, "Emoji & Symbols");
            g_ptr_array_add (results, item_ref (item));
        }
        g_ptr_array_unref (matches);
        return;
    }
    static const gchar *const keywords[] = { "emoji", "symbols", "unicode", "characters" };
    double s = fuzzy_score (query, "Search Emoji & Symbols");
    for (guint i = 0; i < G_N_ELEMENTS (keywords); i++)
        s = MAX (s, 0.85 * fuzzy_score (query, keywords[i]));
    if (s > 0) {
        Item *item = command_item (self);
        item->score = s;
        g_ptr_array_add (results, item);
    }
}

static void
emoji_search_scope (Provider *p, const gchar *query, GPtrArray *results)
{
    match ((EmojiProvider *) p, query, results);
}

static void
emoji_browse (Provider *p, GPtrArray *results)
{
    g_ptr_array_add (results, command_item ((EmojiProvider *) p));
}

/* The scope with an empty query: recent ones, then every emoji
 * (symbols are found by searching). */
static void
emoji_browse_scope (Provider *p, GPtrArray *results)
{
    EmojiProvider *self = (EmojiProvider *) p;
    load (self);
    GHashTable *seen = g_hash_table_new (g_str_hash, g_str_equal);
    gchar **recent = history_recent (self->history, 24, "emoji:", NULL);
    for (int i = 0; recent[i] != NULL; i++) {
        Glyph *g = g_hash_table_lookup (self->by_text, recent[i] + 6);
        if (g != NULL) {
            Item *item = make_item (self, g);
            item_set (&item->section, "Recent");
            g_ptr_array_add (results, item);
            g_hash_table_add (seen, g->text);
        }
    }
    g_strfreev (recent);
    for (guint i = 0; i < self->glyphs->len; i++) {
        Glyph *g = g_ptr_array_index (self->glyphs, i);
        if (strcmp (g->kind, "Emoji") == 0 && !g_hash_table_contains (seen, g->text))
            g_ptr_array_add (results, make_item (self, g));
    }
    g_hash_table_unref (seen);
}

static Item *
emoji_lookup (Provider *p, const gchar *id)
{
    if (strcmp (id, "command:emoji") == 0)
        return command_item ((EmojiProvider *) p);
    return NULL;
}

static const ProviderClass emoji_class = {
    .search = emoji_search,
    .browse = emoji_browse,
    .lookup = emoji_lookup,
    .scope_title = emoji_scope_title,
    .scope_placeholder = emoji_scope_placeholder,
    .search_scope = emoji_search_scope,
    .browse_scope = emoji_browse_scope,
    .grid = emoji_grid,
    .history_prefix = emoji_history_prefix,
};

Provider *
emoji_provider_new (History *history)
{
    EmojiProvider *self = g_new0 (EmojiProvider, 1);
    self->parent.klass = &emoji_class;
    self->by_text = g_hash_table_new (g_str_hash, g_str_equal);
    self->history = history;
    self->paste_works = can_paste ();
    return &self->parent;
}
