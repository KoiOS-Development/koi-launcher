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

/* Lock, log out, suspend, restart, shut down. Inside an Xfce session these
 * go through Xfce (xflock4, xfce4-session-logout) so it can save the
 * session; elsewhere through logind. */
#include <string.h>
#include "koi-launcher.h"

typedef struct {
    const gchar *id;
    const gchar *title;
    const gchar *icon;
    const gchar *const *keywords;   /* NULL-terminated */
    gchar **argv;
    gboolean confirm;
} Command;

typedef struct {
    Provider parent;
    GPtrArray *commands;   /* of Command */
} SystemProvider;

static void
add (SystemProvider *self, const gchar *id, const gchar *title, const gchar *icon,
     const gchar *const *keywords, const gchar *const *argv, gboolean confirm)
{
    Command *c = g_new0 (Command, 1);
    c->id = id;
    c->title = title;
    c->icon = icon;
    c->keywords = keywords;
    c->argv = g_strdupv ((gchar **) argv);
    c->confirm = confirm;
    g_ptr_array_add (self->commands, c);
}

static gboolean
run_command (gpointer data, GError **error)
{
    return spawn ((const gchar *const *) data, error);
}

/* A new Item each time: browse() and "Recent" may show the same
 * command under different sections. */
static Item *
make_item (Command *c)
{
    gchar *id = g_strconcat ("system:", c->id, NULL);
    Item *item = item_new (id, c->title);
    g_free (id);
    gchar *symbolic = g_strconcat (c->icon, "-symbolic", NULL);
    const gchar *icons[] = { c->icon, symbolic, "weather-clear-night-symbolic" };
    /* Adwaita has no suspend icon. */
    gint n = strcmp (c->id, "suspend") == 0 ? 3 : 2;
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) icons, n);
    item_set_icon (item, icon);
    g_object_unref (icon);
    g_free (symbolic);
    item_set (&item->accessory, "System");
    item_set (&item->section, "System");
    Action *action = item_add (item, action_new (c->title, run_command, g_strdupv (c->argv),
                                                 (GDestroyNotify) g_strfreev));
    if (c->confirm)
        action_confirmed (action);
    return item;
}

static void
system_search (Provider *p, const gchar *query, GPtrArray *results)
{
    SystemProvider *self = (SystemProvider *) p;
    for (guint i = 0; i < self->commands->len; i++) {
        Command *c = g_ptr_array_index (self->commands, i);
        double s = fuzzy_score (query, c->title);
        for (int k = 0; c->keywords[k] != NULL; k++)
            s = MAX (s, 0.85 * fuzzy_score (query, c->keywords[k]));
        if (s > 0) {
            Item *item = make_item (c);
            item->score = s;
            g_ptr_array_add (results, item);
        }
    }
}

static void
system_browse (Provider *p, GPtrArray *results)
{
    SystemProvider *self = (SystemProvider *) p;
    for (guint i = 0; i < self->commands->len; i++)
        g_ptr_array_add (results, make_item (g_ptr_array_index (self->commands, i)));
}

static Item *
system_lookup (Provider *p, const gchar *id)
{
    SystemProvider *self = (SystemProvider *) p;
    for (guint i = 0; i < self->commands->len; i++) {
        Command *c = g_ptr_array_index (self->commands, i);
        if (g_str_has_prefix (id, "system:") && strcmp (id + strlen ("system:"), c->id) == 0)
            return make_item (c);
    }
    return NULL;
}

static const ProviderClass system_class = {
    .search = system_search,
    .browse = system_browse,
    .lookup = system_lookup,
};

Provider *
system_provider_new (void)
{
    static const gchar *const lock_keywords[] = { "lock", NULL };
    static const gchar *const logout_keywords[] = { "logout", "sign out", "log off", "exit", NULL };
    static const gchar *const suspend_keywords[] = { "sleep", "standby", NULL };
    static const gchar *const restart_keywords[] = { "reboot", NULL };
    static const gchar *const shutdown_keywords[] = { "power off", "poweroff", "turn off", "halt", NULL };

    SystemProvider *self = g_new0 (SystemProvider, 1);
    self->parent.klass = &system_class;
    self->commands = g_ptr_array_new ();

    const gchar *current = g_getenv ("XDG_CURRENT_DESKTOP");
    gchar *desktop = g_utf8_strup (current != NULL ? current : "", -1);
    gboolean xfce = strstr (desktop, "XFCE") != NULL && have_program ("xfce4-session-logout");
    g_free (desktop);
    const gchar *logout[6] = { NULL };
    if (xfce) {
        logout[0] = "xfce4-session-logout";
        logout[1] = "--logout";
    } else if (g_getenv ("NIRI_SOCKET") != NULL) {
        logout[0] = "niri";
        logout[1] = "msg";
        logout[2] = "action";
        logout[3] = "quit";
        logout[4] = "--skip-confirmation";
    } else if (g_getenv ("XDG_SESSION_ID") != NULL) {
        logout[0] = "loginctl";
        logout[1] = "terminate-session";
        logout[2] = g_getenv ("XDG_SESSION_ID");
    }

    static const gchar *const xflock[] = { "xflock4", NULL };
    static const gchar *const lock_session[] = { "loginctl", "lock-session", NULL };
    add (self, "lock", "Lock Screen", "system-lock-screen", lock_keywords,
         xfce && have_program ("xflock4") ? xflock : lock_session,
         FALSE);
    if (logout[0] != NULL)
        add (self, "logout", "Log Out", "system-log-out", logout_keywords, logout, TRUE);
    static const gchar *const xfce_suspend[] = { "xfce4-session-logout", "--suspend", NULL };
    static const gchar *const suspend[] = { "systemctl", "suspend", NULL };
    add (self, "suspend", "Suspend", "system-suspend", suspend_keywords,
         xfce ? xfce_suspend : suspend,
         FALSE);
    static const gchar *const xfce_reboot[] = { "xfce4-session-logout", "--reboot", NULL };
    static const gchar *const reboot[] = { "systemctl", "reboot", NULL };
    add (self, "restart", "Restart", "system-reboot", restart_keywords,
         xfce ? xfce_reboot : reboot,
         TRUE);
    static const gchar *const xfce_halt[] = { "xfce4-session-logout", "--halt", NULL };
    static const gchar *const poweroff[] = { "systemctl", "poweroff", NULL };
    add (self, "shutdown", "Shut Down", "system-shutdown", shutdown_keywords,
         xfce ? xfce_halt : poweroff,
         TRUE);
    return &self->parent;
}
