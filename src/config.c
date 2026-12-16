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

/* Aliases and hotkeys for items, by item id, in
 * ~/.config/koi-launcher/shortcuts.ini:
 *
 *   [aliases]
 *   app:org.xfce.mousepad.desktop=mp
 *   [hotkeys]
 *   app:org.xfce.mousepad.desktop=<Super>m
 *
 * An alias typed exactly puts its item first; quicklinks also take their
 * argument after it ("gh koi"). A hotkey is an Xfce keyboard shortcut
 * (xfce4-keyboard-shortcuts, /commands/custom/<accel>) running
 * `koi-launcher --run <id>`, so it works while the window is closed;
 * xfsettingsd applies it at once. */
#include <glib/gstdio.h>
#include <string.h>
#include "koi-launcher.h"

static GKeyFile *file = NULL;
static gchar *path = NULL;

static GKeyFile *
config (void)
{
    if (file == NULL)
        config_reload ();
    return file;
}

void
config_reload (void)
{
    if (path == NULL)
        path = g_build_filename (g_get_user_config_dir (), "koi-launcher", "shortcuts.ini", NULL);
    if (file != NULL)
        g_key_file_free (file);
    file = g_key_file_new ();
    g_key_file_load_from_file (file, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
}

/* ---- file ---- */

static gchar *
value_of (const gchar *group, const gchar *id)
{
    gchar *v = g_key_file_get_string (config (), group, id, NULL);
    if (v != NULL && *v == '\0')
        g_clear_pointer (&v, g_free);
    return v;
}

/* value NULL removes it. */
static gboolean
put (const gchar *group, const gchar *id, const gchar *value, GError **error)
{
    GKeyFile *f = config ();
    if (value != NULL)
        g_key_file_set_string (f, group, id, value);
    else if (g_key_file_has_group (f, group) && g_key_file_has_key (f, group, id, NULL))
        g_key_file_remove_key (f, group, id, NULL);
    gchar *dir = g_path_get_dirname (path);
    g_mkdir_with_parents (dir, 0755);
    g_free (dir);
    return g_key_file_save_to_file (f, path, error);
}

/* ---- aliases ---- */

gchar *
config_alias_of (const gchar *id)
{
    return value_of ("aliases", id);
}

gchar *
config_id_for_alias (const gchar *alias)
{
    gchar *stripped = g_strstrip (g_strdup (alias));
    gchar *wanted = g_utf8_strdown (stripped, -1);
    g_free (stripped);
    gchar *found = NULL;
    if (*wanted != '\0' && g_key_file_has_group (config (), "aliases")) {
        gchar **ids = g_key_file_get_keys (config (), "aliases", NULL, NULL);
        for (gchar **id = ids; id != NULL && *id != NULL && found == NULL; id++) {
            gchar *value = g_key_file_get_string (config (), "aliases", *id, NULL);
            gchar *down = value != NULL ? g_utf8_strdown (value, -1) : NULL;
            if (down != NULL && strcmp (down, wanted) == 0)
                found = g_strdup (*id);
            g_free (down);
            g_free (value);
        }
        g_strfreev (ids);
    }
    g_free (wanted);
    return found;
}

gboolean
config_set_alias (const gchar *id, const gchar *alias, GError **error)
{
    gchar *stripped = g_strstrip (g_strdup (alias));
    gchar *a = g_utf8_strdown (stripped, -1);
    g_free (stripped);
    gboolean ok = FALSE;
    if (strchr (a, ' ') != NULL) {
        g_set_error_literal (error, KL_ERROR, KL_ERROR_INVALID, "An alias is one word");
    } else {
        gchar *owner = config_id_for_alias (a);
        if (owner != NULL && strcmp (owner, id) != 0)
            g_set_error (error, KL_ERROR, KL_ERROR_INVALID, "“%s” is already the alias of something else", a);
        else
            ok = put ("aliases", id, *a == '\0' ? NULL : a, error);
        g_free (owner);
    }
    g_free (a);
    return ok;
}

/* ---- hotkeys ---- */

gboolean
config_hotkeys_supported (void)
{
    return have_program ("xfconf-query");
}

gchar *
config_hotkey_of (const gchar *id)
{
    return value_of ("hotkeys", id);
}

gchar *
config_label_of (const gchar *accel)
{
    guint key;
    GdkModifierType mods;
    gtk_accelerator_parse (accel, &key, &mods);
    return gtk_accelerator_get_label (key, mods);
}

/* What an Xfce shortcut runs, or the window-manager action it does. */
static gchar *
shortcut_command (const gchar *accel)
{
    static const gchar *const prefixes[] = { "/commands/custom/", "/xfwm4/custom/", NULL };
    for (const gchar *const *prefix = prefixes; *prefix != NULL; prefix++) {
        gchar *property = g_strconcat (*prefix, accel, NULL);
        const gchar *argv[] = { "xfconf-query", "-c", "xfce4-keyboard-shortcuts", "-p", property, NULL };
        gchar *output = NULL;
        int status;
        gboolean ran = g_spawn_sync (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                                     NULL, NULL, &output, NULL, &status, NULL);
        g_free (property);
        if (ran && status == 0 && output != NULL) {
            g_strstrip (output);
            if (*output != '\0')
                return output;
        }
        g_free (output);
    }
    return NULL;
}

static gboolean
xfconf (const gchar *const *args, GError **error)
{
    GPtrArray *argv = g_ptr_array_new ();
    g_ptr_array_add (argv, "xfconf-query");
    g_ptr_array_add (argv, "-c");
    g_ptr_array_add (argv, "xfce4-keyboard-shortcuts");
    for (const gchar *const *a = args; *a != NULL; a++)
        g_ptr_array_add (argv, (gpointer) *a);
    g_ptr_array_add (argv, NULL);
    gchar *errors = NULL;
    int status = 0;
    gboolean ok = g_spawn_sync (NULL, (gchar **) argv->pdata, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                                &errors, &status, error);
    g_ptr_array_unref (argv);
    if (ok && status != 0) {
        g_strstrip (errors);
        g_set_error (error, KL_ERROR, KL_ERROR_INVALID, "xfconf-query: %s", errors);
        ok = FALSE;
    }
    g_free (errors);
    return ok;
}

static gchar *
executable (void)
{
    gchar *exe = g_file_read_link ("/proc/self/exe", NULL);
    return exe != NULL ? exe : g_strdup ("koi-launcher");
}

gboolean
config_set_hotkey (const gchar *id, const gchar *accel, GError **error)
{
    gchar *old = config_hotkey_of (id);
    gboolean ok = TRUE;
    if (*accel != '\0') {
        gchar *used = shortcut_command (accel);
        gchar *quoted_id = g_shell_quote (id);
        gchar *ours = g_strconcat (" --run ", quoted_id, NULL);
        if (used != NULL && !g_str_has_suffix (used, ours)) {
            gchar *label = config_label_of (accel);
            g_set_error (error, KL_ERROR, KL_ERROR_INVALID, "%s already runs “%s”", label, used);
            g_free (label);
            ok = FALSE;
        } else {
            gchar *property = g_strconcat ("/commands/custom/", accel, NULL);
            gchar *exe = executable ();
            gchar *quoted_exe = g_shell_quote (exe);
            gchar *command = g_strdup_printf ("%s --run %s", quoted_exe, quoted_id);
            const gchar *args[] = { "-p", property, "-n", "-t", "string", "-s", command, NULL };
            ok = xfconf (args, error);
            g_free (command);
            g_free (quoted_exe);
            g_free (exe);
            g_free (property);
        }
        g_free (ours);
        g_free (quoted_id);
        g_free (used);
    }
    if (ok && old != NULL && strcmp (old, accel) != 0) {
        gchar *property = g_strconcat ("/commands/custom/", old, NULL);
        const gchar *args[] = { "-p", property, "-r", NULL };
        ok = xfconf (args, error);
        g_free (property);
    }
    if (ok)
        ok = put ("hotkeys", id, *accel == '\0' ? NULL : accel, error);
    g_free (old);
    return ok;
}

gboolean
config_rename (const gchar *old_id, const gchar *new_id, GError **error)
{
    gchar *alias = config_alias_of (old_id);
    gchar *hotkey = config_hotkey_of (old_id);
    gboolean ok = TRUE;
    if (alias != NULL)
        ok = put ("aliases", old_id, NULL, error) && put ("aliases", new_id, alias, error);
    if (ok && hotkey != NULL)
        ok = config_set_hotkey (old_id, "", error) && config_set_hotkey (new_id, hotkey, error);
    g_free (alias);
    g_free (hotkey);
    return ok;
}

gboolean
config_forget (const gchar *id, GError **error)
{
    if (!put ("aliases", id, NULL, error))
        return FALSE;
    gchar *hotkey = config_hotkey_of (id);
    gboolean ok = hotkey == NULL || config_set_hotkey (id, "", error);
    g_free (hotkey);
    return ok;
}
