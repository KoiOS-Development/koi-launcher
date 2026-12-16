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

/* Installed applications (.desktop files), refreshed when they change. */
#include <string.h>
#include <gio/gdesktopappinfo.h>
#include "koi-launcher.h"

typedef struct {
    Provider parent;
    GPtrArray *apps;   /* of GDesktopAppInfo, refs */
    GAppInfoMonitor *monitor;
} AppsProvider;

static gint
by_name (gconstpointer a, gconstpointer b)
{
    GAppInfo *x = *(GAppInfo *const *) a;
    GAppInfo *y = *(GAppInfo *const *) b;
    return g_utf8_collate (g_app_info_get_display_name (x), g_app_info_get_display_name (y));
}

static void
load (AppsProvider *self)
{
    GPtrArray *list = g_ptr_array_new_with_free_func (g_object_unref);
    GList *all = g_app_info_get_all ();
    for (GList *l = all; l != NULL; l = l->next) {
        if (!G_IS_DESKTOP_APP_INFO (l->data))
            continue;
        GAppInfo *app = l->data;
        const gchar *id = g_app_info_get_id (app);
        if (g_app_info_should_show (app) && id != NULL && strcmp (id, "org.koi.Launcher.desktop") != 0)
            g_ptr_array_add (list, g_object_ref (app));
    }
    g_list_free_full (all, g_object_unref);
    g_ptr_array_sort (list, by_name);
    if (self->apps != NULL)
        g_ptr_array_unref (self->apps);
    self->apps = list;
}

static void
on_changed (GAppInfoMonitor *monitor, gpointer data)
{
    load (data);
}

/* ---- actions ---- */

static gboolean
launch (gpointer data, GError **error)
{
    GAppLaunchContext *context = launch_context ();
    GError *local = NULL;
    g_app_info_launch (data, NULL, context, &local);
    g_object_unref (context);
    if (local != NULL) {
        g_propagate_error (error, local);
        return FALSE;
    }
    return TRUE;
}

typedef struct {
    GDesktopAppInfo *app;
    gchar *action;
} DesktopAction;

static void
desktop_action_free (DesktopAction *d)
{
    g_object_unref (d->app);
    g_free (d->action);
    g_free (d);
}

static gboolean
launch_action (gpointer data, GError **error)
{
    DesktopAction *d = data;
    GAppLaunchContext *context = launch_context ();
    g_desktop_app_info_launch_action (d->app, d->action, context);
    g_object_unref (context);
    return TRUE;
}

static gboolean
show_in_file_manager (gpointer data, GError **error)
{
    gchar *dir = g_path_get_dirname (data);
    GFile *file = g_file_new_for_path (dir);
    gchar *uri = g_file_get_uri (file);
    gboolean ok = open_uri (uri, error);
    g_free (uri);
    g_object_unref (file);
    g_free (dir);
    return ok;
}

static gboolean
copy_func (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

static Item *
make_item (GDesktopAppInfo *app)
{
    GAppInfo *info = G_APP_INFO (app);
    gchar *id = g_strconcat ("app:", g_app_info_get_id (info), NULL);
    Item *item = item_new (id, g_app_info_get_display_name (info));
    g_free (id);
    item_set (&item->subtitle, g_desktop_app_info_get_generic_name (app));
    item_set_icon (item, g_app_info_get_icon (info));
    item_set (&item->accessory, "Application");
    item_set (&item->section, "Applications");
    item_add (item, action_new ("Open Application", launch, g_object_ref (app), g_object_unref));
    /* Desktop actions: "New Private Window", ... */
    const gchar *const *actions = g_desktop_app_info_list_actions (app);
    for (int i = 0; actions != NULL && actions[i] != NULL; i++) {
        DesktopAction *d = g_new0 (DesktopAction, 1);
        d->app = g_object_ref (app);
        d->action = g_strdup (actions[i]);
        gchar *title = g_desktop_app_info_get_action_name (app, actions[i]);
        item_add (item, action_new (title, launch_action, d, (GDestroyNotify) desktop_action_free));
        g_free (title);
    }
    const gchar *file = g_desktop_app_info_get_filename (app);
    if (file != NULL) {
        item_add (item, action_new ("Show in File Manager", show_in_file_manager, g_strdup (file), g_free));
        action_with_shortcut (item_add (item, action_new ("Copy Desktop File Path", copy_func, g_strdup (file),
                                                          g_free)),
                              GDK_KEY_c, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    }
    return item;
}

/* ---- Provider ---- */

static void
apps_search (Provider *p, const gchar *query, GPtrArray *results)
{
    AppsProvider *self = (AppsProvider *) p;
    for (guint i = 0; i < self->apps->len; i++) {
        GDesktopAppInfo *app = g_ptr_array_index (self->apps, i);
        double s = fuzzy_score (query, g_app_info_get_display_name (G_APP_INFO (app)));
        const gchar *generic = g_desktop_app_info_get_generic_name (app);
        if (generic != NULL)
            s = MAX (s, 0.8 * fuzzy_score (query, generic));
        const gchar *const *keywords = g_desktop_app_info_get_keywords (app);
        for (int k = 0; keywords != NULL && keywords[k] != NULL; k++)
            s = MAX (s, 0.7 * fuzzy_score (query, keywords[k]));
        const gchar *exec = g_app_info_get_executable (G_APP_INFO (app));
        if (exec != NULL) {
            gchar *basename = g_path_get_basename (exec);
            s = MAX (s, 0.7 * fuzzy_score (query, basename));
            g_free (basename);
        }
        if (s > 0) {
            Item *item = make_item (app);
            item->score = s;
            g_ptr_array_add (results, item);
        }
    }
}

static void
apps_browse (Provider *p, GPtrArray *results)
{
    AppsProvider *self = (AppsProvider *) p;
    for (guint i = 0; i < self->apps->len; i++)
        g_ptr_array_add (results, make_item (g_ptr_array_index (self->apps, i)));
}

static Item *
apps_lookup (Provider *p, const gchar *id)
{
    if (!g_str_has_prefix (id, "app:"))
        return NULL;
    GDesktopAppInfo *app = g_desktop_app_info_new (id + 4);
    if (app == NULL)
        return NULL;
    Item *item = g_app_info_should_show (G_APP_INFO (app)) ? make_item (app) : NULL;
    g_object_unref (app);
    return item;
}

static const ProviderClass apps_class = {
    .search = apps_search,
    .browse = apps_browse,
    .lookup = apps_lookup,
};

Provider *
apps_provider_new (void)
{
    AppsProvider *self = g_new0 (AppsProvider, 1);
    self->parent.klass = &apps_class;
    self->monitor = g_app_info_monitor_get ();
    g_signal_connect (self->monitor, "changed", G_CALLBACK (on_changed), self);
    load (self);
    return &self->parent;
}
