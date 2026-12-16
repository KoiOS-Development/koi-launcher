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

/* Links ("debian.org", "https://...") and web-search fallbacks, all in the
 * system's default browser. Firefox-family browsers search with their own
 * default engine (`--search`); others get a search URL. */
#include <string.h>
#include <gio/gdesktopappinfo.h>
#include "koi-launcher.h"

/* The default browser and how to start it with extra arguments. */
typedef struct {
    gchar *name;
    GIcon *icon;     /* a ref, or NULL */
    gchar **argv;
    /* Understands `--search <query>` (Firefox, Zen, LibreWolf, ...). */
    gboolean firefox_like;
} Browser;

static const gchar *const FIREFOX_FAMILY[] = {
    "firefox", "zen", "librewolf", "floorp", "waterfox", "icecat", "iceweasel", "mullvad"
};
/* Search URL for browsers without --search. */
#define SEARCH_URL "https://www.google.com/search?q="

static void
browser_free (Browser *b)
{
    if (b == NULL)
        return;
    g_free (b->name);
    g_clear_object (&b->icon);
    g_strfreev (b->argv);
    g_free (b);
}

/* A new ref, or NULL. */
static GIcon *
themed (const gchar *first, const gchar *second)
{
    const gchar *names[] = { first, second };
    return g_themed_icon_new_from_names ((gchar **) names, 2);
}

/* text may be NULL (no match). */
static gboolean
is_firefox (const gchar *text)
{
    if (text == NULL)
        return FALSE;
    gchar *t = g_utf8_strdown (text, -1);
    gboolean found = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS (FIREFOX_FAMILY) && !found; i++)
        found = strstr (t, FIREFOX_FAMILY[i]) != NULL;
    g_free (t);
    return found;
}

/* first + " " + argv joined by spaces, checked for a Firefox-family name. */
static gboolean
is_firefox_command (const gchar *first, gchar **argv)
{
    if (first == NULL)
        return FALSE;
    gchar *joined = g_strjoinv (" ", argv);
    gchar *text = g_strconcat (first, " ", joined, NULL);
    gboolean found = is_firefox (text);
    g_free (text);
    g_free (joined);
    return found;
}

/* ~/.config/xfce4/helpers.rc names a helper (WebBrowser=custom-WebBrowser)
 * in <data dir>/xfce4/helpers/, whose X-XFCE-Commands is the browser. */
static Browser *
from_xfce_helper (void)
{
    gchar *helper_name = NULL;
    GPtrArray *config_dirs = g_ptr_array_new ();
    g_ptr_array_add (config_dirs, (gpointer) g_get_user_config_dir ());
    for (const gchar *const *d = g_get_system_config_dirs (); *d != NULL; d++)
        g_ptr_array_add (config_dirs, (gpointer) *d);
    for (guint i = 0; i < config_dirs->len && helper_name == NULL; i++) {
        gchar *path = g_build_filename (g_ptr_array_index (config_dirs, i), "xfce4", "helpers.rc", NULL);
        gchar *text = NULL;
        if (g_file_get_contents (path, &text, NULL, NULL)) {
            /* No group header in helpers.rc: give it one. */
            gchar *data = g_strconcat ("[helpers]\n", text, NULL);
            GKeyFile *rc = g_key_file_new ();
            if (g_key_file_load_from_data (rc, data, -1, G_KEY_FILE_NONE, NULL))
                helper_name = g_key_file_get_string (rc, "helpers", "WebBrowser", NULL);
            g_key_file_free (rc);
            g_free (data);
        }
        g_free (text);
        g_free (path);
    }
    g_ptr_array_unref (config_dirs);
    if (helper_name == NULL)
        return NULL;

    GPtrArray *data_dirs = g_ptr_array_new ();
    g_ptr_array_add (data_dirs, (gpointer) g_get_user_data_dir ());
    for (const gchar *const *d = g_get_system_data_dirs (); *d != NULL; d++)
        g_ptr_array_add (data_dirs, (gpointer) *d);
    Browser *found = NULL;
    for (guint i = 0; i < data_dirs->len && found == NULL; i++) {
        gchar *file_name = g_strconcat (helper_name, ".desktop", NULL);
        gchar *path = g_build_filename (g_ptr_array_index (data_dirs, i), "xfce4", "helpers", file_name, NULL);
        g_free (file_name);
        GKeyFile *helper = g_key_file_new ();
        gchar *commands = NULL;
        gchar **parts = NULL;
        gchar **argv = NULL;
        gchar *name = NULL;
        gchar *icon = NULL;
        if (g_key_file_load_from_file (helper, path, G_KEY_FILE_NONE, NULL)
            && (commands = g_key_file_get_string (helper, "Desktop Entry", "X-XFCE-Commands", NULL)) != NULL
            && (parts = g_strsplit (commands, ";", 0))[0] != NULL
            && g_shell_parse_argv (parts[0], NULL, &argv, NULL)
            && (name = g_key_file_get_locale_string (helper, "Desktop Entry", "Name", NULL, NULL)) != NULL
            && (icon = g_key_file_has_key (helper, "Desktop Entry", "Icon", NULL)
                    ? g_key_file_get_string (helper, "Desktop Entry", "Icon", NULL)
                    : g_strdup ("web-browser")) != NULL) {
            Browser *b = g_new0 (Browser, 1);
            b->argv = argv;
            argv = NULL;
            b->name = name;
            name = NULL;
            b->icon = themed (icon, "web-browser");
            /* Custom helpers are named after the command
             * ("app.zen_browser.zen"): use the app's own name if it has
             * a .desktop file under the icon's or the command's name. */
            gchar *basename = g_path_get_basename (b->argv[0]);
            const gchar *ids[] = { icon, basename };
            for (guint k = 0; k < G_N_ELEMENTS (ids); k++) {
                gchar *desktop_id = g_strconcat (ids[k], ".desktop", NULL);
                GDesktopAppInfo *app = g_desktop_app_info_new (desktop_id);
                g_free (desktop_id);
                if (app != NULL) {
                    g_free (b->name);
                    b->name = g_strdup (g_app_info_get_display_name (G_APP_INFO (app)));
                    GIcon *app_icon = g_app_info_get_icon (G_APP_INFO (app));
                    if (app_icon != NULL) {
                        g_object_unref (b->icon);
                        b->icon = g_object_ref (app_icon);
                    }
                    g_object_unref (app);
                    break;
                }
            }
            g_free (basename);
            b->firefox_like = is_firefox_command (helper_name, b->argv);
            found = b;
        }
        g_free (icon);
        g_free (name);
        g_strfreev (argv);
        g_strfreev (parts);
        g_free (commands);
        g_key_file_free (helper);
        g_free (path);
    }
    g_ptr_array_unref (data_dirs);
    g_free (helper_name);
    return found;
}

static Browser *
browser_find (void)
{
    GAppInfo *default_app = g_app_info_get_default_for_uri_scheme ("https");
    GDesktopAppInfo *info = NULL;
    if (G_IS_DESKTOP_APP_INFO (default_app))
        info = G_DESKTOP_APP_INFO (default_app);
    else
        g_clear_object (&default_app);
    /* Xfce's "Web Browser" (exo-open) only forwards to the browser
     * chosen in Preferred Applications: ask the helper for the real one. */
    if (info == NULL || g_strcmp0 (g_app_info_get_id (G_APP_INFO (info)), "xfce4-web-browser.desktop") == 0) {
        Browser *helper = from_xfce_helper ();
        if (helper != NULL) {
            g_clear_object (&info);
            return helper;
        }
    }
    if (info == NULL)
        return NULL;
    Browser *b = g_new0 (Browser, 1);
    b->name = g_strdup (g_app_info_get_display_name (G_APP_INFO (info)));
    GIcon *icon = g_app_info_get_icon (G_APP_INFO (info));
    b->icon = icon != NULL ? g_object_ref (icon) : NULL;
    gchar *flatpak = g_desktop_app_info_get_string (info, "X-Flatpak");
    if (flatpak != NULL) {
        const gchar *argv[] = { "flatpak", "run", flatpak, NULL };
        b->argv = g_strdupv ((gchar **) argv);
    } else {
        const gchar *argv[] = { g_app_info_get_executable (G_APP_INFO (info)), NULL };
        b->argv = g_strdupv ((gchar **) argv);
    }
    g_free (flatpak);
    b->firefox_like = is_firefox_command (g_app_info_get_id (G_APP_INFO (info)), b->argv);
    g_object_unref (info);
    return b;
}

static gboolean
browser_search (Browser *b, const gchar *query, GError **error)
{
    GPtrArray *args = g_ptr_array_new_with_free_func (g_free);
    for (int i = 0; b->argv[i] != NULL; i++)
        g_ptr_array_add (args, g_strdup (b->argv[i]));
    if (b->firefox_like) {
        g_ptr_array_add (args, g_strdup ("--search"));
        g_ptr_array_add (args, g_strdup (query));
    } else {
        gchar *escaped = g_uri_escape_string (query, NULL, TRUE);
        g_ptr_array_add (args, g_strconcat (SEARCH_URL, escaped, NULL));
        g_free (escaped);
    }
    g_ptr_array_add (args, NULL);
    gboolean ok = spawn ((const gchar *const *) args->pdata, error);
    g_ptr_array_unref (args);
    return ok;
}

/* ---- WebProvider ---- */

typedef struct {
    Provider parent;
    GRegex *link;
} WebProvider;

typedef struct {
    Browser *browser;
    gchar *query;
} SearchData;

static void
search_data_free (SearchData *d)
{
    browser_free (d->browser);
    g_free (d->query);
    g_free (d);
}

static gboolean
search_in_browser (gpointer data, GError **error)
{
    SearchData *d = data;
    return browser_search (d->browser, d->query, error);
}

static gboolean
open_func (gpointer data, GError **error)
{
    return open_uri (data, error);
}

static gboolean
copy_func (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

/* Takes icon. */
static Item *
fallback (const gchar *query, const gchar *section, const gchar *title, GIcon *icon)
{
    gchar *id = g_strconcat ("search:", title, NULL);
    Item *item = item_new (id, title);
    g_free (id);
    item_set (&item->subtitle, query);
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Web");
    item_set (&item->section, section);
    item->group = GROUP_FALLBACK;
    item->remember = FALSE;
    return item;
}

static void
web_search (Provider *p, const gchar *query, GPtrArray *results)
{
    WebProvider *self = (WebProvider *) p;
    if (g_regex_match (self->link, query, 0, NULL)) {
        gchar *uri = strstr (query, "://") != NULL ? g_strdup (query) : g_strconcat ("https://", query, NULL);
        Item *item = item_new ("link", query);
        item_set (&item->subtitle, uri);
        GIcon *icon = themed ("web-browser", "web-browser-symbolic");
        item_set_icon (item, icon);
        g_object_unref (icon);
        item_set (&item->accessory, "Link");
        item_set (&item->section, "Link");
        item->group = GROUP_TOP;
        item->remember = FALSE;
        item_add (item, action_new ("Open Link", open_func, g_strdup (uri), g_free));
        item_add (item, action_new ("Copy Link", copy_func, g_strdup (uri), g_free));
        g_ptr_array_add (results, item);
        g_free (uri);
    }

    gchar *section = g_strdup_printf ("Use “%s” with…", query);
    Browser *browser = browser_find ();
    if (browser != NULL) {
        gchar *title = g_strdup_printf ("Search with %s", browser->name);
        GIcon *icon = browser->icon != NULL ? g_object_ref (browser->icon) : g_themed_icon_new ("web-browser");
        Item *browser_item = fallback (query, section, title, icon);
        /* Above Wikipedia. */
        browser_item->score = 1;
        SearchData *d = g_new0 (SearchData, 1);
        d->browser = browser;
        d->query = g_strdup (query);
        item_add (browser_item, action_new (title, search_in_browser, d, (GDestroyNotify) search_data_free));
        item_add (browser_item, action_new ("Copy Query", copy_func, g_strdup (query), g_free));
        g_ptr_array_add (results, browser_item);
        g_free (title);
    }

    gchar *escaped = g_uri_escape_string (query, NULL, TRUE);
    gchar *wiki = g_strconcat ("https://en.wikipedia.org/w/index.php?search=", escaped, NULL);
    g_free (escaped);
    const gchar *names[] = { "accessories-dictionary", "accessories-dictionary-symbolic", "web-browser" };
    Item *wiki_item = fallback (query, section, "Search Wikipedia",
                                g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names)));
    item_add (wiki_item, action_new ("Search Wikipedia", open_func, g_strdup (wiki), g_free));
    item_add (wiki_item, action_new ("Copy Search Link", copy_func, wiki, g_free));
    g_ptr_array_add (results, wiki_item);
    g_free (section);
}

static const ProviderClass web_class = {
    .search = web_search,
};

Provider *
web_provider_new (void)
{
    WebProvider *self = g_new0 (WebProvider, 1);
    self->parent.klass = &web_class;
    self->link = g_regex_new ("^([a-z][a-z0-9+.-]*:\\/\\/\\S+|[\\w-]+(\\.[\\w-]+)*\\.[a-z]{2,}(:\\d+)?(\\/\\S*)?)$",
                              G_REGEX_CASELESS, 0, NULL);
    return &self->parent;
}
