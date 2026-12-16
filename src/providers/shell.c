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

/* "> command": run a shell command, quietly or in a terminal. */
#include "koi-launcher.h"

static gboolean
run (gpointer data, GError **error)
{
    const gchar *argv[] = { "sh", "-c", data, NULL };
    return spawn (argv, error);
}

/* The terminal stays open with a shell after the command ends. */
static gboolean
run_in_terminal (gpointer data, GError **error)
{
    gchar *script = g_strconcat (data, "; exec \"${SHELL:-sh}\"", NULL);
    const gchar *argv[] = { "xfce4-terminal", "-x", "sh", "-c", script, NULL };
    if (!have_program ("xfce4-terminal")) {
        argv[0] = "x-terminal-emulator";
        argv[1] = "-e";
    }
    gboolean ok = spawn (argv, error);
    g_free (script);
    return ok;
}

static gboolean
copy_command (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

static void
shell_search (Provider *p, const gchar *query, GPtrArray *results)
{
    if (!g_str_has_prefix (query, ">"))
        return;
    gchar *command = g_strstrip (g_strdup (query + 1));
    if (*command == '\0') {
        g_free (command);
        return;
    }
    Item *item = item_new ("shell", command);
    item_set (&item->subtitle, "Run shell command");
    const gchar *names[] = { "utilities-terminal", "utilities-terminal-symbolic" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Shell");
    item_set (&item->section, "Shell");
    item->group = GROUP_TOP;
    item->remember = FALSE;
    item_add (item, action_new ("Run", run, g_strdup (command), g_free));
    item_add (item, action_new ("Run in Terminal", run_in_terminal, g_strdup (command), g_free));
    action_with_shortcut (item_add (item, action_new ("Copy Command", copy_command, g_strdup (command), g_free)),
                          GDK_KEY_c, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    g_ptr_array_add (results, item);
    g_free (command);
}

static const ProviderClass shell_class = {
    .search = shell_search,
};

Provider *
shell_provider_new (void)
{
    Provider *self = g_new0 (Provider, 1);
    self->klass = &shell_class;
    return self;
}
