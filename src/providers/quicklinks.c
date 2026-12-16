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

/* Saved links, folders and URIs, in ~/.config/koi-launcher/quicklinks.ini:
 *
 *   [Debian Packages]
 *   link=https://packages.debian.org/search?keywords={query}
 *
 * Placeholders: {query} (or {argument}): text typed after the alias
 * ("deb nginx"), or asked for in a form; {clipboard}; {date} (YYYY-MM-DD).
 * In web links they are URL-escaped. Aliases live in config.c, like every
 * item's. */
#include <string.h>
#include "koi-launcher.h"

/* Reference counted (g_rc_box): items' actions keep the links they were
 * made from, even after a reload replaces the list. */
typedef struct {
    gchar *name;
    gchar *link;
    gchar *icon;   /* or NULL */
} Link;

typedef struct {
    Provider parent;
    GPtrArray *links;   /* of Link */
    gchar *path;
} QuicklinksProvider;

static void reload (QuicklinksProvider *self);

static void
link_clear (Link *l)
{
    g_free (l->name);
    g_free (l->link);
    g_free (l->icon);
}

static Link *
link_ref (Link *l)
{
    return g_rc_box_acquire (l);
}

static void
link_unref (Link *l)
{
    g_rc_box_release_full (l, (GDestroyNotify) link_clear);
}

static gchar *
link_id (Link *l)
{
    return g_strconcat ("quicklink:", l->name, NULL);
}

static gboolean
link_takes_argument (Link *l)
{
    return strstr (l->link, "{query}") != NULL || strstr (l->link, "{argument}") != NULL;
}

/* Every old in s replaced by new (s itself if either is empty). */
static gchar *
replace (const gchar *s, const gchar *old, const gchar *new)
{
    GString *str = g_string_new (s);
    if (*s != '\0' && *old != '\0' && strcmp (old, new) != 0)
        g_string_replace (str, old, new, 0);
    return g_string_free (str, FALSE);
}

/* ---- links ---- */

static void
add_link (GKeyFile *file, const gchar *name, const gchar *link)
{
    g_key_file_set_string (file, name, "link", link);
}

/* A few examples on first run, so the file shows how it works. */
static void
seed (QuicklinksProvider *self)
{
    GKeyFile *file = g_key_file_new ();
    add_link (file, "Debian Packages", "https://packages.debian.org/search?keywords={query}");
    add_link (file, "GitHub Search", "https://github.com/search?q={query}");
    add_link (file, "YouTube", "https://www.youtube.com/results?search_query={query}");
    add_link (file, "Downloads", "~/Downloads");
    GError *error = NULL;
    gboolean ok = g_key_file_set_comment (file, NULL, NULL,
        " Quicklinks for koi-launcher. Placeholders: {query}, {clipboard}, {date}.\n"
        " Aliases (\"deb nginx\") are set in the launcher: Ctrl+K > Set Alias.", &error);
    gchar *dir = g_path_get_dirname (self->path);
    if (ok) {
        g_mkdir_with_parents (dir, 0755);
        ok = g_key_file_save_to_file (file, self->path, &error)
            && config_set_alias ("quicklink:Debian Packages", "deb", &error)
            && config_set_alias ("quicklink:GitHub Search", "gh", &error)
            && config_set_alias ("quicklink:YouTube", "yt", &error);
    }
    if (!ok) {
        g_warning ("can't write %s: %s", self->path, error->message);
        g_error_free (error);
    }
    g_free (dir);
    g_key_file_free (file);
}

static gint
by_name (gconstpointer a, gconstpointer b)
{
    const Link *x = *(Link *const *) a;
    const Link *y = *(Link *const *) b;
    return g_utf8_collate (x->name, y->name);
}

static void
reload (QuicklinksProvider *self)
{
    GPtrArray *list = g_ptr_array_new_with_free_func ((GDestroyNotify) link_unref);
    GKeyFile *file = g_key_file_new ();
    if (g_key_file_load_from_file (file, self->path, G_KEY_FILE_NONE, NULL)) {
        gchar **groups = g_key_file_get_groups (file, NULL);
        for (int i = 0; groups[i] != NULL; i++) {
            const gchar *name = groups[i];
            GError *error = NULL;
            gchar *link = g_key_file_get_string (file, name, "link", &error);
            gchar *icon = NULL;
            if (link != NULL && g_key_file_has_key (file, name, "icon", &error))
                icon = g_key_file_get_string (file, name, "icon", &error);
            if (error != NULL) {
                g_warning ("%s [%s]: %s", self->path, name, error->message);
                g_error_free (error);
                g_free (link);
                g_free (icon);
                continue;
            }
            Link *l = g_rc_box_new0 (Link);
            l->name = g_strdup (name);
            l->link = link;
            l->icon = icon;
            g_ptr_array_add (list, l);
        }
        g_strfreev (groups);
        g_ptr_array_sort (list, by_name);
    }
    g_key_file_free (file);
    if (self->links != NULL)
        g_ptr_array_unref (self->links);
    self->links = list;
}

static void
quicklinks_reload (Provider *p)
{
    reload ((QuicklinksProvider *) p);
}

static Link *
find (QuicklinksProvider *self, const gchar *id)
{
    for (guint i = 0; i < self->links->len; i++) {
        Link *l = g_ptr_array_index (self->links, i);
        gchar *link_id_ = link_id (l);
        gboolean same = strcmp (link_id_, id) == 0;
        g_free (link_id_);
        if (same)
            return l;
    }
    return NULL;
}

/* ---- opening ---- */

/* "https://github.com/search?q={query}" → "https://github.com/";
 * other links lose their placeholders. */
static gchar *
base_of (const gchar *link)
{
    const gchar *start = strstr (link, "://");
    if (start == NULL) {
        gchar *without_query = replace (link, "{query}", "");
        gchar *base = replace (without_query, "{argument}", "");
        g_free (without_query);
        return base;
    }
    const gchar *slash = strchr (start + 3, '/');
    return slash == NULL ? g_strdup (link) : g_strndup (link, slash - link + 1);
}

static gchar *
site_name (const gchar *site)
{
    const gchar *start = strstr (site, "://");
    const gchar *name = start == NULL ? site : start + 3;
    if (g_str_has_prefix (name, "www."))
        name += 4;
    return g_str_has_suffix (name, "/") ? g_strndup (name, strlen (name) - 1) : g_strdup (name);
}

static gboolean
is_web (const gchar *link)
{
    return g_str_has_prefix (link, "http://") || g_str_has_prefix (link, "https://");
}

/* with_clipboard: reading the clipboard runs a nested main loop, which
 * handles later keystrokes inside the current one (scrambled text,
 * Enter on stale results): only when opening, and only if needed. */
static gchar *
expand (const gchar *link, const gchar *argument, gboolean with_clipboard)
{
    gboolean web = is_web (link);
    gchar *clipboard = g_strdup ("{clipboard}");
    if (with_clipboard && strstr (link, "{clipboard}") != NULL) {
        g_free (clipboard);
        clipboard = gtk_clipboard_wait_for_text (gtk_clipboard_get_default (gdk_display_get_default ()));
        if (clipboard == NULL)
            clipboard = g_strdup ("");
    }
    GDateTime *now = g_date_time_new_now_local ();
    gchar *date = g_date_time_format (now, "%Y-%m-%d");
    g_date_time_unref (now);
    gchar *escaped_argument = web ? g_uri_escape_string (argument, NULL, TRUE) : g_strdup (argument);
    gchar *escaped_clipboard = web ? g_uri_escape_string (clipboard, NULL, TRUE) : g_strdup (clipboard);
    gchar *a = replace (link, "{query}", escaped_argument);
    gchar *b = replace (a, "{argument}", escaped_argument);
    gchar *c = replace (b, "{clipboard}", escaped_clipboard);
    gchar *result = replace (c, "{date}", date);
    g_free (a);
    g_free (b);
    g_free (c);
    g_free (escaped_argument);
    g_free (escaped_clipboard);
    g_free (date);
    g_free (clipboard);
    return result;
}

static gchar *
to_uri (const gchar *target)
{
    if (g_str_has_prefix (target, "~/") || strcmp (target, "~") == 0) {
        gchar *path = g_strconcat (g_get_home_dir (), target + 1, NULL);
        GFile *file = g_file_new_for_path (path);
        gchar *uri = g_file_get_uri (file);
        g_object_unref (file);
        g_free (path);
        return uri;
    }
    if (g_str_has_prefix (target, "/")) {
        GFile *file = g_file_new_for_path (target);
        gchar *uri = g_file_get_uri (file);
        g_object_unref (file);
        return uri;
    }
    return g_strdup (target);
}

/* argument: NULL for none. */
static gboolean
open_link (Link *l, const gchar *argument, GError **error)
{
    gchar *expanded = expand (l->link, argument != NULL ? argument : "", TRUE);
    gchar *uri = to_uri (expanded);
    gboolean ok = open_uri (uri, error);
    g_free (uri);
    g_free (expanded);
    return ok;
}

/* A new ref. */
static GIcon *
themed (const gchar *first, const gchar *second)
{
    const gchar *names[] = { first, second };
    return g_themed_icon_new_from_names ((gchar **) names, 2);
}

/* A new ref. */
static GIcon *
icon_for (Link *l)
{
    if (l->icon != NULL)
        return themed (l->icon, "web-browser");
    if (is_web (l->link))
        return themed ("web-browser", "web-browser-symbolic");
    gchar *uri = to_uri (l->link);
    GIcon *icon = NULL;
    if (g_str_has_prefix (uri, "file://")) {
        GFile *file = g_file_new_for_uri (uri);
        if (g_file_query_file_type (file, G_FILE_QUERY_INFO_NONE, NULL) == G_FILE_TYPE_DIRECTORY)
            icon = themed ("folder", "folder-symbolic");
        else
            icon = themed ("text-x-generic", "text-x-generic-symbolic");
        g_object_unref (file);
        g_free (uri);
        return icon;
    }
    /* mailto:, steam://, ...: the icon of the app that opens them. */
    gchar *scheme = g_uri_parse_scheme (uri);
    if (scheme != NULL) {
        GAppInfo *app = g_app_info_get_default_for_uri_scheme (scheme);
        if (app != NULL && g_app_info_get_icon (app) != NULL)
            icon = g_object_ref (g_app_info_get_icon (app));
        g_clear_object (&app);
        g_free (scheme);
    }
    g_free (uri);
    return icon != NULL ? icon : themed ("emblem-symbolic-link", "insert-link");
}

/* ---- actions and forms ---- */

/* What an action or form works on. */
typedef struct {
    QuicklinksProvider *self;
    Link *link;        /* a ref, or NULL (Create Quicklink) */
    gchar *argument;   /* or NULL */
} LinkData;

static LinkData *
link_data_new (QuicklinksProvider *self, Link *l, const gchar *argument)
{
    LinkData *d = g_new0 (LinkData, 1);
    d->self = self;
    d->link = l != NULL ? link_ref (l) : NULL;
    d->argument = g_strdup (argument);
    return d;
}

static void
link_data_free (LinkData *d)
{
    if (d->link != NULL)
        link_unref (d->link);
    g_free (d->argument);
    g_free (d);
}

static gboolean
open_action (gpointer data, GError **error)
{
    LinkData *d = data;
    return open_link (d->link, d->argument, error);
}

static gboolean
open_site (gpointer data, GError **error)
{
    gchar *uri = to_uri (data);
    gboolean ok = open_uri (uri, error);
    g_free (uri);
    return ok;
}

static gboolean
copy_link (gpointer data, GError **error)
{
    LinkData *d = data;
    gchar *expanded = expand (d->link->link, d->argument != NULL ? d->argument : "", TRUE);
    copy_text (expanded);
    g_free (expanded);
    return TRUE;
}

static gboolean
open_with_argument (GHashTable *values, gpointer data, GError **error)
{
    LinkData *d = data;
    return open_link (d->link, g_hash_table_lookup (values, "query"), error);
}

static Form *
argument_form (QuicklinksProvider *self, Link *l)
{
    Form *form = form_new (l->name, "Open", open_with_argument, link_data_new (self, l, NULL),
                           (GDestroyNotify) link_data_free);
    form_add (form, "query", "Query", "", l->link);
    form->hide_after = TRUE;
    return form;
}

/* A stripped copy of a form value ("" if missing). */
static gchar *
form_value (GHashTable *values, const gchar *key)
{
    const gchar *value = g_hash_table_lookup (values, key);
    return g_strstrip (g_strdup (value != NULL ? value : ""));
}

static gboolean
save (GHashTable *values, gpointer data, GError **error)
{
    LinkData *d = data;
    QuicklinksProvider *self = d->self;
    Link *existing = d->link;
    gboolean ok = FALSE;
    gchar *name = form_value (values, "name");
    gchar *link = form_value (values, "link");
    GKeyFile *file = NULL;
    gchar *id = NULL;
    gchar *alias = NULL;
    gchar *owner = NULL;
    gchar *existing_id = existing != NULL ? link_id (existing) : NULL;
    if (*name == '\0' || *link == '\0') {
        g_set_error_literal (error, KL_ERROR, KL_ERROR_INVALID, "Name and link are required");
        goto out;
    }
    if (strchr (name, '[') != NULL || strchr (name, ']') != NULL) {
        g_set_error_literal (error, KL_ERROR, KL_ERROR_INVALID, "A name can't contain [ or ]");
        goto out;
    }
    file = g_key_file_new ();
    g_key_file_load_from_file (file, self->path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    if ((existing == NULL || strcmp (existing->name, name) != 0) && g_key_file_has_group (file, name)) {
        g_set_error (error, KL_ERROR, KL_ERROR_INVALID, "There is already a quicklink “%s”", name);
        goto out;
    }

    id = g_strconcat ("quicklink:", name, NULL);
    /* Check the alias before writing anything. */
    gchar *stripped_alias = form_value (values, "alias");
    alias = g_utf8_strdown (stripped_alias, -1);
    g_free (stripped_alias);
    owner = config_id_for_alias (alias);
    if (*alias != '\0' && owner != NULL && strcmp (owner, id) != 0
        && (existing == NULL || strcmp (owner, existing_id) != 0)) {
        g_set_error (error, KL_ERROR, KL_ERROR_INVALID, "“%s” is already the alias of something else", alias);
        goto out;
    }

    if (existing != NULL && strcmp (existing->name, name) != 0) {
        if (!g_key_file_remove_group (file, existing->name, error)
            || !config_rename (existing_id, id, error))
            goto out;
    }
    g_key_file_set_string (file, name, "link", link);
    gchar *dir = g_path_get_dirname (self->path);
    g_mkdir_with_parents (dir, 0755);
    g_free (dir);
    if (!g_key_file_save_to_file (file, self->path, error) || !config_set_alias (id, alias, error))
        goto out;
    reload (self);
    ok = TRUE;
out:
    g_free (name);
    g_free (link);
    g_free (id);
    g_free (alias);
    g_free (owner);
    g_free (existing_id);
    if (file != NULL)
        g_key_file_free (file);
    return ok;
}

/* existing: NULL to create. */
static Form *
edit_form (QuicklinksProvider *self, Link *existing)
{
    Form *form = form_new (existing != NULL ? "Edit Quicklink" : "Create Quicklink",
                           existing != NULL ? "Save" : "Create", save, link_data_new (self, existing, NULL),
                           (GDestroyNotify) link_data_free);
    form_add (form, "name", "Name", existing != NULL ? existing->name : "", "Debian Packages");
    form_add (form, "link", "Link", existing != NULL ? existing->link : "",
              "https://packages.debian.org/search?keywords={query}");
    gchar *alias = NULL;
    if (existing != NULL) {
        gchar *id = link_id (existing);
        alias = config_alias_of (id);
        g_free (id);
    }
    form_add (form, "alias", "Alias", alias != NULL ? alias : "", "deb (optional)");
    g_free (alias);
    return form;
}

static gboolean
delete_link (gpointer data, GError **error)
{
    LinkData *d = data;
    GKeyFile *file = g_key_file_new ();
    gchar *id = link_id (d->link);
    gboolean ok = g_key_file_load_from_file (file, d->self->path, G_KEY_FILE_KEEP_COMMENTS, error)
        && g_key_file_remove_group (file, d->link->name, error)
        && g_key_file_save_to_file (file, d->self->path, error)
        && config_forget (id, error);
    g_free (id);
    g_key_file_free (file);
    if (ok)
        reload (d->self);
    return ok;
}

/* ---- items ---- */

static Item *
create_item (QuicklinksProvider *self)
{
    Item *item = item_new ("command:create-quicklink", "Create Quicklink");
    const gchar *names[] = { "bookmark-new", "list-add", "list-add-symbolic" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    Form *form = edit_form (self, NULL);
    item_add (item, action_showing ("Create Quicklink", form));
    form_unref (form);
    return item;
}

/* argument: already typed after the alias, or NULL. */
static Item *
make_item (QuicklinksProvider *self, Link *l, const gchar *argument)
{
    gchar *id = link_id (l);
    Item *item = item_new (id, l->name);
    /* Shown while typing: no clipboard read here (see expand). */
    if (argument != NULL) {
        gchar *subtitle = expand (l->link, argument, FALSE);
        item_set (&item->subtitle, subtitle);
        g_free (subtitle);
    } else {
        item_set (&item->subtitle, l->link);
    }
    GIcon *icon = icon_for (l);
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Quicklink");
    item_set (&item->section, "Quicklinks");

    gchar *title = g_strdup_printf ("Open %s", l->name);
    if (argument != NULL || !link_takes_argument (l)) {
        item_add (item, action_new (title, open_action, link_data_new (self, l, argument),
                                    (GDestroyNotify) link_data_free));
    } else {
        gchar *alias = config_alias_of (id);
        /* Enter fills in "gh "; Enter again with nothing typed opens
         * the site itself. */
        gchar *site = base_of (l->link);
        if (alias != NULL) {
            gchar *name = site_name (site);
            gchar *site_title = g_strdup_printf ("Open %s", name);
            gchar *text = g_strconcat (alias, " ", NULL);
            item_add (item, action_completing (site_title, text, open_site, g_strdup (site), g_free));
            g_free (text);
            g_free (site_title);
            g_free (name);
        } else {
            Form *form = argument_form (self, l);
            item_add (item, action_showing (title, form));
            form_unref (form);
        }
        g_free (site);
        g_free (alias);
    }
    g_free (title);
    action_with_shortcut (item_add (item, action_new ("Copy Link", copy_link, link_data_new (self, l, argument),
                                                      (GDestroyNotify) link_data_free)),
                          GDK_KEY_c, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    Form *form = edit_form (self, l);
    item_add (item, action_showing ("Edit Quicklink…", form));
    form_unref (form);
    item_add (item, action_staying_open (action_confirmed (
        action_new ("Delete Quicklink", delete_link, link_data_new (self, l, NULL), (GDestroyNotify) link_data_free))));
    g_free (id);
    return item;
}

/* ---- Provider ---- */

static void
quicklinks_search (Provider *p, const gchar *query, GPtrArray *results)
{
    QuicklinksProvider *self = (QuicklinksProvider *) p;
    /* "gh koi": the alias of a link with {query}, then its argument. */
    const gchar *space = strchr (query, ' ');
    if (space != NULL && space > query) {
        gchar *alias = g_strndup (query, space - query);
        gchar *argument = g_strstrip (g_strdup (space + 1));
        gchar *id = config_id_for_alias (alias);
        Link *l = id != NULL ? find (self, id) : NULL;
        if (l != NULL && link_takes_argument (l) && *argument != '\0') {
            Item *item = make_item (self, l, argument);
            item->group = GROUP_TOP;
            item_set (&item->section, "Quicklink");
            g_ptr_array_add (results, item);
        }
        g_free (id);
        g_free (argument);
        g_free (alias);
    }

    for (guint i = 0; i < self->links->len; i++) {
        Link *l = g_ptr_array_index (self->links, i);
        double s = fuzzy_score (query, l->name);
        if (s > 0) {
            Item *item = make_item (self, l, NULL);
            item->score = s;
            g_ptr_array_add (results, item);
        }
    }

    static const gchar *const keywords[] = { "quicklink", "bookmark", "new link" };
    double s = fuzzy_score (query, "Create Quicklink");
    for (guint i = 0; i < G_N_ELEMENTS (keywords); i++)
        s = MAX (s, 0.8 * fuzzy_score (query, keywords[i]));
    if (s > 0) {
        Item *item = create_item (self);
        item->score = s;
        g_ptr_array_add (results, item);
    }
}

static void
quicklinks_browse (Provider *p, GPtrArray *results)
{
    QuicklinksProvider *self = (QuicklinksProvider *) p;
    g_ptr_array_add (results, create_item (self));
    for (guint i = 0; i < self->links->len; i++)
        g_ptr_array_add (results, make_item (self, g_ptr_array_index (self->links, i), NULL));
}

static Item *
quicklinks_lookup (Provider *p, const gchar *id)
{
    QuicklinksProvider *self = (QuicklinksProvider *) p;
    if (strcmp (id, "command:create-quicklink") == 0)
        return create_item (self);
    Link *l = find (self, id);
    return l != NULL ? make_item (self, l, NULL) : NULL;
}

static const ProviderClass quicklinks_class = {
    .search = quicklinks_search,
    .browse = quicklinks_browse,
    .lookup = quicklinks_lookup,
    .reload = quicklinks_reload,
};

Provider *
quicklinks_provider_new (void)
{
    QuicklinksProvider *self = g_new0 (QuicklinksProvider, 1);
    self->parent.klass = &quicklinks_class;
    self->path = g_build_filename (g_get_user_config_dir (), "koi-launcher", "quicklinks.ini", NULL);
    if (!g_file_test (self->path, G_FILE_TEST_EXISTS))
        seed (self);
    reload (self);
    return &self->parent;
}
