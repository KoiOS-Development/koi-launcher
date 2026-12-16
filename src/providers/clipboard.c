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

/* Clipboard History: everything copied (text, links, emails, colours,
 * files, images), with the app it came from, in
 * $XDG_DATA_HOME/koi-launcher/clipboard/ (history.ini + images/).
 *
 * The launcher runs in the background, so it can watch the clipboard all
 * the time, but only on X11: a Wayland client only hears about clipboard
 * changes while it has focus. Copies marked secret by password managers
 * (x-kde-passwordManagerHint) are skipped. */
#include <math.h>
#include <string.h>
#include <glib/gstdio.h>
#include <gio/gdesktopappinfo.h>
#include <gdk/gdkx.h>
#include "koi-launcher.h"

typedef enum {
    CLIP_TEXT, CLIP_LINK, CLIP_EMAIL, CLIP_COLOR, CLIP_FILES, CLIP_IMAGE
} ClipKind;

static const gchar *
kind_to_key (ClipKind kind)
{
    switch (kind) {
    case CLIP_LINK: return "link";
    case CLIP_EMAIL: return "email";
    case CLIP_COLOR: return "color";
    case CLIP_FILES: return "files";
    case CLIP_IMAGE: return "image";
    default: return "text";
    }
}

static ClipKind
kind_from_key (const gchar *key)
{
    if (g_strcmp0 (key, "link") == 0)
        return CLIP_LINK;
    if (g_strcmp0 (key, "email") == 0)
        return CLIP_EMAIL;
    if (g_strcmp0 (key, "color") == 0)
        return CLIP_COLOR;
    if (g_strcmp0 (key, "files") == 0)
        return CLIP_FILES;
    if (g_strcmp0 (key, "image") == 0)
        return CLIP_IMAGE;
    return CLIP_TEXT;
}

static const gchar *
kind_label (ClipKind kind)
{
    switch (kind) {
    case CLIP_LINK: return "Link";
    case CLIP_EMAIL: return "Email";
    case CLIP_COLOR: return "Color";
    case CLIP_FILES: return "Files";
    case CLIP_IMAGE: return "Image";
    default: return "Text";
    }
}

/* Reference counted: items' actions keep the entries they act on alive
 * after they leave the history. */
typedef struct {
    gchar *id;
    ClipKind kind;
    /* The text; for FILES one URI per line; for IMAGE the PNG's name. */
    gchar *text;
    gchar *app;          /* or NULL */
    gint64 time;
    gboolean pinned;
    /* Images only. */
    int width;
    int height;
    gchar *hash;         /* or NULL */
    /* casefold()ed text, for searching. */
    gchar *folded;
    /* Worked out on first display (NULL until then). */
    gchar *title;
    GIcon *icon;
    gint refs;
} ClipEntry;

static ClipEntry *
clip_entry_new (void)
{
    ClipEntry *e = g_new0 (ClipEntry, 1);
    e->refs = 1;
    return e;
}

static gpointer
clip_entry_ref (gpointer p)
{
    ClipEntry *e = p;
    e->refs++;
    return e;
}

static void
clip_entry_unref (gpointer p)
{
    ClipEntry *e = p;
    if (e == NULL || --e->refs > 0)
        return;
    g_free (e->id);
    g_free (e->text);
    g_free (e->app);
    g_free (e->hash);
    g_free (e->folded);
    g_free (e->title);
    g_clear_object (&e->icon);
    g_free (e);
}

/* The watcher and the store: one per process, alive while hidden (never
 * freed). */
#define MAX_ENTRIES 500
/* Bigger copies are left out (a whole log file, say). */
#define MAX_TEXT (256 * 1024)
/* The text of all entries together, which history.ini holds and every copy
 * rewrites: past it, the oldest unpinned entries go. */
#define MAX_TOTAL_TEXT (2 * 1024 * 1024)

typedef struct {
    GPtrArray *entries;          /* of ClipEntry, newest first */
    gchar *dir;
    GtkClipboard *clipboard;
    GHashTable *wm_classes;      /* lowercase WM_CLASS → desktop id, or NULL */
    guint pending;
    guint clears;                /* times the history was cleared */
} ClipboardHistory;

static ClipboardHistory *instance = NULL;

static void history_load (ClipboardHistory *self);
static void history_save (ClipboardHistory *self);
static ClipKind classify (const gchar *text);
static gboolean parse_color (const gchar *text, GdkRGBA *color);
static gchar *active_app (ClipboardHistory *self);

static gboolean
on_pending (gpointer data);
static void
on_owner_change (GtkClipboard *clipboard, GdkEvent *event, gpointer data)
{
    ClipboardHistory *self = data;
    /* Some apps set the clipboard several times in a row. */
    if (self->pending != 0)
        g_source_remove (self->pending);
    self->pending = g_timeout_add (120, on_pending, self);
}

static ClipboardHistory *
history_get_default (void)
{
    if (instance != NULL)
        return instance;
    ClipboardHistory *self = instance = g_new0 (ClipboardHistory, 1);
    self->entries = g_ptr_array_new_with_free_func (clip_entry_unref);
    self->dir = g_build_filename (g_get_user_data_dir (), "koi-launcher", "clipboard", NULL);
    history_load (self);
    self->clipboard = gtk_clipboard_get_default (gdk_display_get_default ());
    g_signal_connect (self->clipboard, "owner-change", G_CALLBACK (on_owner_change), self);
    return self;
}

/* A new string. */
static gchar *
image_path (ClipboardHistory *self, ClipEntry *e)
{
    return g_build_filename (self->dir, "images", e->text, NULL);
}

/* ---- watching ---- */

static void add_text (ClipboardHistory *self, ClipKind kind, const gchar *text, const gchar *app);
static void add_copied_text (ClipboardHistory *self, const gchar *text, const gchar *app);
static void add_image (ClipboardHistory *self, GdkPixbuf *pixbuf, const gchar *app);

static gboolean
all_local (gchar **uris)
{
    for (gchar **u = uris; *u != NULL; u++)
        if (!g_str_has_prefix (*u, "file://"))
            return FALSE;
    return TRUE;
}

/* The callbacks below get the copying app (a new string or NULL) as data. */

static void
on_text (GtkClipboard *c, const gchar *text, gpointer data)
{
    gchar *app = data;
    add_copied_text (instance, text, app);
    g_free (app);
}

static void
on_uris (GtkClipboard *c, gchar **uris, gpointer data)
{
    gchar *app = data;
    if (uris != NULL && uris[0] != NULL && all_local (uris)) {
        gchar *joined = g_strjoinv ("\n", uris);
        add_text (instance, CLIP_FILES, joined, app);
        g_free (joined);
        g_free (app);
    } else {
        gtk_clipboard_request_text (c, on_text, app);
    }
}

static void
on_image (GtkClipboard *c, GdkPixbuf *pixbuf, gpointer data)
{
    gchar *app = data;
    if (pixbuf != NULL)
        add_image (instance, pixbuf, app);
    g_free (app);
}

static void
on_targets (GtkClipboard *c, GdkAtom *atoms, gint n_atoms, gpointer data)
{
    if (atoms == NULL || n_atoms <= 0)
        return;
    for (gint i = 0; i < n_atoms; i++) {
        gchar *name = gdk_atom_name (atoms[i]);
        gboolean secret = g_strcmp0 (name, "x-kde-passwordManagerHint") == 0;
        g_free (name);
        if (secret)
            return;
    }
    /* Who copied: the active window now, not when the data arrives. */
    gchar *app = active_app (instance);
    if (gtk_targets_include_uri (atoms, n_atoms))
        gtk_clipboard_request_uris (c, on_uris, app);
    else if (gtk_targets_include_text (atoms, n_atoms))
        gtk_clipboard_request_text (c, on_text, app);
    else if (gtk_targets_include_image (atoms, n_atoms, FALSE))
        gtk_clipboard_request_image (c, on_image, app);
    else
        g_free (app);
}

static gboolean
on_pending (gpointer data)
{
    ClipboardHistory *self = data;
    self->pending = 0;
    gtk_clipboard_request_targets (self->clipboard, on_targets, NULL);
    return G_SOURCE_REMOVE;
}

/* text.strip () == "" */
static gboolean
is_blank (const gchar *text)
{
    for (const gchar *p = text; *p != '\0'; p++)
        if (!g_ascii_isspace (*p))
            return FALSE;
    return TRUE;
}

static void
add_copied_text (ClipboardHistory *self, const gchar *text, const gchar *app)
{
    if (text == NULL || strlen (text) > MAX_TEXT || is_blank (text))
        return;
    add_text (self, classify (text), text, app);
}

static gint64
now (void)
{
    return g_get_real_time () / 1000000;
}

static gchar *
new_id (void)
{
    return g_strdup_printf ("%" G_GINT64_FORMAT, g_get_real_time ());
}

/* Moves entry i to the top, as just copied. */
static void
move_to_top (ClipboardHistory *self, guint i)
{
    ClipEntry *old = g_ptr_array_steal_index (self->entries, i);
    old->time = now ();
    g_ptr_array_insert (self->entries, 0, old);
}

static void trim (ClipboardHistory *self);

static void
add_text (ClipboardHistory *self, ClipKind kind, const gchar *text, const gchar *app)
{
    /* Copied again: move it to the top, keeping where it came from. */
    for (guint i = 0; i < self->entries->len; i++) {
        ClipEntry *old = g_ptr_array_index (self->entries, i);
        if (old->kind != CLIP_IMAGE && strcmp (old->text, text) == 0) {
            move_to_top (self, i);
            history_save (self);
            return;
        }
    }
    ClipEntry *e = clip_entry_new ();
    e->id = new_id ();
    e->kind = kind;
    e->text = g_strdup (text);
    e->app = g_strdup (app);
    e->time = now ();
    e->folded = g_utf8_casefold (text, -1);
    g_ptr_array_insert (self->entries, 0, e);
    trim (self);
    history_save (self);
}

/* Hashing and saving a copied image take a while (a 4K screenshot: about
 * 30 ms and 200 ms or more), so a thread does them. It touches nothing but
 * its ImageJob; the entries stay on the main thread. */
typedef struct {
    GdkPixbuf *pixbuf;
    gchar *path;                 /* where to save it */
    GHashTable *known;           /* hashes of the images held when copied */
    ClipEntry *entry;            /* id, app and time; the rest when done */
    guint clears;
    gboolean saved;
    GError *error;
} ImageJob;

static void
image_job_free (ImageJob *job)
{
    g_object_unref (job->pixbuf);
    g_free (job->path);
    g_hash_table_unref (job->known);
    clip_entry_unref (job->entry);
    g_clear_error (&job->error);
    g_free (job);
}

static void
image_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
    ImageJob *job = data;
    const guint8 *pixels = gdk_pixbuf_read_pixels (job->pixbuf);
    gsize length = gdk_pixbuf_get_byte_length (job->pixbuf);
    job->entry->hash = g_compute_checksum_for_data (G_CHECKSUM_SHA1, pixels, length);
    /* Copied before: the main thread moves that one up. */
    if (!g_hash_table_contains (job->known, job->entry->hash))
        job->saved = gdk_pixbuf_save (job->pixbuf, job->path, "png", &job->error, NULL);
    g_task_return_boolean (task, TRUE);
}

/* Newest first: where an entry copied at that time goes. */
static guint
position_for (ClipboardHistory *self, gint64 time)
{
    guint i = 0;
    while (i < self->entries->len && ((ClipEntry *) g_ptr_array_index (self->entries, i))->time > time)
        i++;
    return i;
}

static void
image_done (GObject *source, GAsyncResult *result, gpointer data)
{
    ClipboardHistory *self = instance;
    ImageJob *job = g_task_get_task_data (G_TASK (result));
    ClipEntry *e = job->entry;
    if (job->error != NULL)
        g_warning ("can't save copied image: %s", job->error->message);
    /* Cleared since: it goes with the rest. */
    gboolean wanted = job->clears == self->clears;
    for (guint i = 0; wanted && i < self->entries->len; i++) {
        ClipEntry *old = g_ptr_array_index (self->entries, i);
        if (old->kind == CLIP_IMAGE && g_strcmp0 (old->hash, e->hash) == 0) {
            move_to_top (self, i);
            history_save (self);
            wanted = FALSE;
        }
    }
    if (wanted && job->saved) {
        g_ptr_array_insert (self->entries, (gint) position_for (self, e->time), clip_entry_ref (e));
        trim (self);
        history_save (self);
    } else if (job->saved) {
        g_unlink (job->path);
    }
}

static void
add_image (ClipboardHistory *self, GdkPixbuf *pixbuf, const gchar *app)
{
    ImageJob *job = g_new0 (ImageJob, 1);
    job->pixbuf = g_object_ref (pixbuf);
    job->known = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < self->entries->len; i++) {
        ClipEntry *old = g_ptr_array_index (self->entries, i);
        if (old->kind == CLIP_IMAGE)
            g_hash_table_add (job->known, g_strdup (old->hash));
    }
    job->clears = self->clears;
    ClipEntry *e = job->entry = clip_entry_new ();
    e->id = new_id ();
    e->kind = CLIP_IMAGE;
    e->text = g_strconcat (e->id, ".png", NULL);
    e->app = g_strdup (app);
    e->time = now ();
    e->width = gdk_pixbuf_get_width (pixbuf);
    e->height = gdk_pixbuf_get_height (pixbuf);
    e->folded = g_strdup ("image");
    gchar *images = g_build_filename (self->dir, "images", NULL);
    g_mkdir_with_parents (images, 0700);
    g_free (images);
    job->path = image_path (self, e);
    GTask *task = g_task_new (NULL, NULL, image_done, NULL);
    g_task_set_task_data (task, job, (GDestroyNotify) image_job_free);
    g_task_run_in_thread (task, image_thread);
    g_object_unref (task);
}

static void
remove_at (ClipboardHistory *self, guint i)
{
    ClipEntry *e = g_ptr_array_index (self->entries, i);
    if (e->kind == CLIP_IMAGE) {
        gchar *path = image_path (self, e);
        g_unlink (path);
        g_free (path);
    }
    g_ptr_array_remove_index (self->entries, i);
}

static gsize
total_text (ClipboardHistory *self)
{
    gsize total = 0;
    for (guint i = 0; i < self->entries->len; i++) {
        ClipEntry *e = g_ptr_array_index (self->entries, i);
        if (e->kind != CLIP_IMAGE)
            total += strlen (e->text);
    }
    return total;
}

/* Oldest unpinned entries go first; the newest stays. Too much text: only
 * text goes, as an image holds none. */
static void
trim (ClipboardHistory *self)
{
    gsize total = total_text (self);
    for (gint i = (gint) self->entries->len - 1;
         i > 0 && (self->entries->len > MAX_ENTRIES || total > MAX_TOTAL_TEXT); i--) {
        ClipEntry *e = g_ptr_array_index (self->entries, i);
        gboolean image = e->kind == CLIP_IMAGE;
        if (e->pinned || (image && self->entries->len <= MAX_ENTRIES))
            continue;
        if (!image)
            total -= strlen (e->text);
        remove_at (self, i);
    }
}

static void
history_remove (ClipboardHistory *self, ClipEntry *e)
{
    for (guint i = 0; i < self->entries->len; i++)
        if (g_ptr_array_index (self->entries, i) == e) {
            remove_at (self, i);
            break;
        }
    history_save (self);
}

static void
history_clear_unpinned (ClipboardHistory *self)
{
    for (gint i = (gint) self->entries->len - 1; i >= 0; i--)
        if (!((ClipEntry *) g_ptr_array_index (self->entries, i))->pinned)
            remove_at (self, i);
    self->clears++;
    history_save (self);
}

static void
history_set_pinned (ClipboardHistory *self, ClipEntry *e, gboolean pinned)
{
    e->pinned = pinned;
    history_save (self);
}

/* Put an entry back on the clipboard (the watcher then moves it up). */
static void
history_copy (ClipboardHistory *self, ClipEntry *e)
{
    switch (e->kind) {
    case CLIP_FILES: {
        gchar **uris = g_strsplit (e->text, "\n", -1);
        copy_files ((const gchar *const *) uris);
        g_strfreev (uris);
        break;
    }
    case CLIP_IMAGE: {
        gchar *path = image_path (self, e);
        GError *err = NULL;
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file (path, &err);
        if (pixbuf != NULL) {
            gtk_clipboard_set_image (self->clipboard, pixbuf);
            gtk_clipboard_store (self->clipboard);
            g_object_unref (pixbuf);
        } else {
            g_warning ("can't load %s: %s", path, err->message);
            g_error_free (err);
        }
        g_free (path);
        break;
    }
    default:
        copy_text (e->text);
        break;
    }
}

/* ---- the copying app ---- */

/* A 32-bit property: GDK hands those over as longs. */
static gulong
cardinal (GdkWindow *window, const gchar *property, const gchar *type_name)
{
    GdkAtom type;
    gint format, length = 0;
    guchar *data = NULL;
    gulong value = 0;
    if (gdk_property_get (window, gdk_atom_intern (property, FALSE), gdk_atom_intern (type_name, FALSE),
                          0, 1, FALSE, &type, &format, &length, &data)
        && length >= (gint) sizeof (gulong))
        value = *((gulong *) data);
    g_free (data);
    return value;
}

static void
put_class (GHashTable *table, gchar *key, const gchar *id, gboolean replace)
{
    if (replace || !g_hash_table_contains (table, key))
        g_hash_table_insert (table, key, g_strdup (id));
    else
        g_free (key);
}

/* A new string or NULL. */
static gchar *
app_for_class (ClipboardHistory *self, const gchar *instance_name, const gchar *class_name)
{
    if (self->wm_classes == NULL) {
        self->wm_classes = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
        GList *all = g_app_info_get_all ();
        for (GList *l = all; l != NULL; l = l->next) {
            GAppInfo *info = l->data;
            if (!G_IS_DESKTOP_APP_INFO (info))
                continue;
            GDesktopAppInfo *desktop = G_DESKTOP_APP_INFO (info);
            const gchar *id = g_app_info_get_id (info);
            const gchar *wm = g_desktop_app_info_get_startup_wm_class (desktop);
            if (wm != NULL)
                put_class (self->wm_classes, g_utf8_strdown (wm, -1), id, TRUE);
            gchar *base_name = g_str_has_suffix (id, ".desktop")
                ? g_strndup (id, strlen (id) - 8) : g_strdup (id);
            put_class (self->wm_classes, g_utf8_strdown (base_name, -1), id, FALSE);
            /* org.gnome.Nautilus: also "nautilus". */
            const gchar *dot = strrchr (base_name, '.');
            if (dot != NULL)
                put_class (self->wm_classes, g_utf8_strdown (dot + 1, -1), id, FALSE);
            const gchar *exe = g_app_info_get_executable (info);
            if (exe != NULL) {
                gchar *exe_name = g_path_get_basename (exe);
                put_class (self->wm_classes, g_utf8_strdown (exe_name, -1), id, FALSE);
                g_free (exe_name);
            }
            g_free (base_name);
        }
        g_list_free_full (all, g_object_unref);
    }
    gchar *class_down = g_utf8_strdown (class_name, -1);
    const gchar *id = g_hash_table_lookup (self->wm_classes, class_down);
    g_free (class_down);
    if (id == NULL) {
        gchar *instance_down = g_utf8_strdown (instance_name, -1);
        id = g_hash_table_lookup (self->wm_classes, instance_down);
        g_free (instance_down);
    }
    return g_strdup (id);
}

/* Desktop file id of the active window's app, or its WM_CLASS. X11 only.
 * A new string or NULL. */
static gchar *
active_app (ClipboardHistory *self)
{
    GdkDisplay *display = gdk_display_get_default ();
    if (!GDK_IS_X11_DISPLAY (display))
        return NULL;
    GdkWindow *root = gdk_screen_get_root_window (gdk_display_get_default_screen (display));
    Window xid = (Window) cardinal (root, "_NET_ACTIVE_WINDOW", "WINDOW");
    /* 0, or one of ours (the launcher stays "active" after hiding). */
    if (xid == 0)
        return NULL;
    GdkWindow *known = gdk_x11_window_lookup_for_display (display, xid);
    if (known != NULL && gdk_window_get_window_type (known) != GDK_WINDOW_FOREIGN)
        return NULL;
    GdkWindow *window = gdk_x11_window_foreign_new_for_display (display, xid);
    if (window == NULL)
        return NULL;
    GdkAtom type;
    gint format, length = 0;
    guchar *data = NULL;
    gdk_x11_display_error_trap_push (display);
    gboolean ok = gdk_property_get (window, gdk_atom_intern ("WM_CLASS", FALSE),
                                    gdk_atom_intern ("STRING", FALSE), 0, 1024, FALSE,
                                    &type, &format, &length, &data);
    gdk_x11_display_error_trap_pop_ignored (display);
    g_object_unref (window);
    if (!ok || data == NULL || length <= 0) {
        g_free (data);
        return NULL;
    }
    /* Two NUL-terminated strings: instance, class. */
    gchar *instance_name = g_strndup ((const gchar *) data, length);
    gsize n = strlen (instance_name);
    gchar *class_name = n + 1 < (gsize) length
        ? g_strndup ((const gchar *) data + n + 1, length - n - 1) : g_strdup (instance_name);
    g_free (data);
    gchar *app = app_for_class (self, instance_name, class_name);
    g_free (instance_name);
    if (app == NULL)
        return class_name;
    g_free (class_name);
    return app;
}

/* ---- storage ---- */

static gchar *
index_path (ClipboardHistory *self)
{
    return g_build_filename (self->dir, "history.ini", NULL);
}

static gint
newest_first (gconstpointer pa, gconstpointer pb)
{
    const ClipEntry *a = *(ClipEntry *const *) pa, *b = *(ClipEntry *const *) pb;
    return a->time > b->time ? -1 : (a->time < b->time ? 1 : 0);
}

/* One entry of history.ini; NULL (with error set) if it's broken. */
static ClipEntry *
load_entry (GKeyFile *file, const gchar *group, GError **error)
{
    ClipEntry *e = clip_entry_new ();
    e->id = g_strdup (group);
    gchar *kind = g_key_file_get_string (file, group, "kind", error);
    if (kind == NULL)
        goto fail;
    e->kind = kind_from_key (kind);
    g_free (kind);
    if ((e->text = g_key_file_get_string (file, group, "text", error)) == NULL)
        goto fail;
    if (g_key_file_has_key (file, group, "app", NULL)
        && (e->app = g_key_file_get_string (file, group, "app", error)) == NULL)
        goto fail;
    GError *err = NULL;
    e->time = g_key_file_get_int64 (file, group, "time", &err);
    if (err != NULL)
        goto fail_err;
    if (g_key_file_has_key (file, group, "pinned", NULL)) {
        e->pinned = g_key_file_get_boolean (file, group, "pinned", &err);
        if (err != NULL)
            goto fail_err;
    }
    if (e->kind == CLIP_IMAGE) {
        e->width = g_key_file_get_integer (file, group, "width", &err);
        if (err != NULL)
            goto fail_err;
        e->height = g_key_file_get_integer (file, group, "height", &err);
        if (err != NULL)
            goto fail_err;
        if ((e->hash = g_key_file_get_string (file, group, "hash", error)) == NULL)
            goto fail;
        e->folded = g_strdup ("image");
    } else {
        e->folded = g_utf8_casefold (e->text, -1);
    }
    return e;
fail_err:
    g_propagate_error (error, err);
fail:
    clip_entry_unref (e);
    return NULL;
}

static void
history_load (ClipboardHistory *self)
{
    GKeyFile *file = g_key_file_new ();
    gchar *path = index_path (self);
    gboolean ok = g_key_file_load_from_file (file, path, G_KEY_FILE_NONE, NULL);
    g_free (path);
    if (!ok) {
        g_key_file_free (file);
        return;
    }
    gchar **groups = g_key_file_get_groups (file, NULL);
    for (gchar **group = groups; *group != NULL; group++) {
        GError *err = NULL;
        ClipEntry *e = load_entry (file, *group, &err);
        if (e != NULL) {
            g_ptr_array_add (self->entries, e);
        } else {
            g_warning ("clipboard history: %s", err->message);
            g_error_free (err);
        }
    }
    g_strfreev (groups);
    g_key_file_free (file);
    g_ptr_array_sort (self->entries, newest_first);
}

static void
history_save (ClipboardHistory *self)
{
    GKeyFile *file = g_key_file_new ();
    for (guint i = 0; i < self->entries->len; i++) {
        ClipEntry *e = g_ptr_array_index (self->entries, i);
        g_key_file_set_string (file, e->id, "kind", kind_to_key (e->kind));
        g_key_file_set_string (file, e->id, "text", e->text);
        if (e->app != NULL)
            g_key_file_set_string (file, e->id, "app", e->app);
        g_key_file_set_int64 (file, e->id, "time", e->time);
        if (e->pinned)
            g_key_file_set_boolean (file, e->id, "pinned", TRUE);
        if (e->kind == CLIP_IMAGE) {
            g_key_file_set_integer (file, e->id, "width", e->width);
            g_key_file_set_integer (file, e->id, "height", e->height);
            g_key_file_set_string (file, e->id, "hash", e->hash);
        }
    }
    /* What people copy is private: only the user may read it. */
    g_mkdir_with_parents (self->dir, 0700);
    gchar *path = index_path (self);
    GError *err = NULL;
    if (g_key_file_save_to_file (file, path, &err)) {
        g_chmod (path, 0600);
    } else {
        g_warning ("can't save %s: %s", path, err->message);
        g_error_free (err);
    }
    g_free (path);
    g_key_file_free (file);
}

/* ---- what was copied ---- */

static ClipKind
classify (const gchar *text)
{
    gchar *t = g_strstrip (g_strdup (text));
    ClipKind kind = CLIP_TEXT;
    GdkRGBA color;
    if (strchr (t, '\n') != NULL || strlen (t) > 2048)
        kind = CLIP_TEXT;
    else if (parse_color (t, &color))
        kind = CLIP_COLOR;
    else if (g_regex_match_simple ("^(https?|ftp)://[^\\s]+$|^www\\.[^\\s]+\\.[a-z]{2,}[^\\s]*$", t,
                                   G_REGEX_CASELESS, 0))
        kind = CLIP_LINK;
    else if (g_regex_match_simple ("^(mailto:)?[^@\\s]+@[^@\\s]+\\.[a-z]{2,}$", t, G_REGEX_CASELESS, 0))
        kind = CLIP_EMAIL;
    g_free (t);
    return kind;
}

static int
hex_byte (const gchar *hex, int at)
{
    gchar *s = g_strndup (hex + at, 2);
    int v = (int) g_ascii_strtoull (s, NULL, 16);
    g_free (s);
    return v;
}

static double
hue (double p, double q, double t)
{
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0 / 6) return p + (q - p) * 6 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}

static void
hsl_to_rgb (double h, double s, double l, double *r, double *g, double *b)
{
    h = fmod (fmod (h, 360) + 360, 360) / 360;
    if (s == 0) {
        *r = *g = *b = l;
        return;
    }
    double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    double p = 2 * l - q;
    *r = hue (p, q, h + 1.0 / 3);
    *g = hue (p, q, h);
    *b = hue (p, q, h - 1.0 / 3);
}

/* A number of rgb()/hsl(): "([0-9.]+)(%?)" with optional spaces, and
 * "deg" allowed after it. */
#define NUMBER "\\s*([0-9.]+)(?:deg)?(%?)\\s*"
#define SEP "[,\\s]"

/* #rgb, #rgba, #rrggbb, #rrggbbaa, rgb()/rgba(), hsl()/hsla(). Colour
 * names ("red") are left as text. */
static gboolean
parse_color (const gchar *text, GdkRGBA *color)
{
    static GRegex *functional = NULL;
    *color = (GdkRGBA) { 0, 0, 0, 1 };
    gchar *stripped = g_strstrip (g_strdup (text));
    gchar *t = g_utf8_strdown (stripped, -1);
    g_free (stripped);
    if (g_regex_match_simple ("^#([0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$", t, 0, 0)) {
        gchar *hex = g_strdup (t + 1);
        if (strlen (hex) <= 4) {
            GString *b = g_string_new (NULL);
            for (const gchar *c = hex; *c != '\0'; c++)
                g_string_append_c (g_string_append_c (b, *c), *c);
            g_free (hex);
            hex = g_string_free (b, FALSE);
        }
        color->red = hex_byte (hex, 0) / 255.0;
        color->green = hex_byte (hex, 2) / 255.0;
        color->blue = hex_byte (hex, 4) / 255.0;
        color->alpha = strlen (hex) == 8 ? hex_byte (hex, 6) / 255.0 : 1;
        g_free (hex);
        g_free (t);
        return TRUE;
    }
    if (functional == NULL)
        functional = g_regex_new ("^(rgba?|hsla?)\\(" NUMBER SEP NUMBER SEP NUMBER "(?:[,/]" NUMBER ")?\\)$",
                                  0, 0, NULL);
    GMatchInfo *m = NULL;
    if (functional == NULL || !g_regex_match (functional, t, 0, &m)) {
        g_match_info_free (m);
        g_free (t);
        return FALSE;
    }
    gchar *fn = g_match_info_fetch (m, 1);
    double v[4];
    gboolean percent[4];
    for (int i = 0; i < 4; i++) {
        gchar *s = g_match_info_fetch (m, 2 + 2 * i);
        v[i] = s != NULL && *s != '\0' ? g_ascii_strtod (s, NULL) : (i == 3 ? 1 : 0);
        g_free (s);
        gchar *p = g_match_info_fetch (m, 3 + 2 * i);
        percent[i] = g_strcmp0 (p, "%") == 0;
        g_free (p);
    }
    double alpha = percent[3] ? v[3] / 100 : v[3];
    if (g_str_has_prefix (fn, "rgb")) {
        color->red = percent[0] ? v[0] / 100 : v[0] / 255;
        color->green = percent[1] ? v[1] / 100 : v[1] / 255;
        color->blue = percent[2] ? v[2] / 100 : v[2] / 255;
    } else {
        hsl_to_rgb (v[0], v[1] / 100, v[2] / 100, &color->red, &color->green, &color->blue);
    }
    color->alpha = CLAMP (alpha, 0, 1);
    g_free (fn);
    g_match_info_free (m);
    g_free (t);
    return color->red <= 1 && color->green <= 1 && color->blue <= 1;
}

static int
byte_of (double v)
{
    return (int) round (CLAMP (v, 0, 1) * 255);
}

/* 0.5, not 0.50 */
static gchar *
short_number (double v)
{
    gchar *s = g_strdup_printf ("%.2f", v);
    gsize n = strlen (s);
    while (n > 0 && s[n - 1] == '0')
        s[--n] = '\0';
    if (n > 0 && s[n - 1] == '.')
        s[--n] = '\0';
    return s;
}

static gchar *
to_hex (const GdkRGBA *c)
{
    if (c->alpha < 1)
        return g_strdup_printf ("#%02X%02X%02X%02X", byte_of (c->red), byte_of (c->green), byte_of (c->blue),
                                byte_of (c->alpha));
    return g_strdup_printf ("#%02X%02X%02X", byte_of (c->red), byte_of (c->green), byte_of (c->blue));
}

static gchar *
to_rgb (const GdkRGBA *c)
{
    if (c->alpha < 1) {
        gchar *a = short_number (c->alpha);
        gchar *s = g_strdup_printf ("rgba(%d, %d, %d, %s)", byte_of (c->red), byte_of (c->green),
                                    byte_of (c->blue), a);
        g_free (a);
        return s;
    }
    return g_strdup_printf ("rgb(%d, %d, %d)", byte_of (c->red), byte_of (c->green), byte_of (c->blue));
}

static gchar *
to_hsl (const GdkRGBA *c)
{
    double max = MAX (c->red, MAX (c->green, c->blue));
    double min = MIN (c->red, MIN (c->green, c->blue));
    double l = (max + min) / 2;
    double h = 0, s = 0;
    if (max != min) {
        double d = max - min;
        s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
        if (max == c->red)
            h = (c->green - c->blue) / d + (c->green < c->blue ? 6 : 0);
        else if (max == c->green)
            h = (c->blue - c->red) / d + 2;
        else
            h = (c->red - c->green) / d + 4;
        h *= 60;
    }
    gchar *hsl = g_strdup_printf ("%d, %d%%, %d%%", (int) round (h), (int) round (s * 100), (int) round (l * 100));
    gchar *result;
    if (c->alpha < 1) {
        gchar *a = short_number (c->alpha);
        result = g_strdup_printf ("hsla(%s, %s)", hsl, a);
        g_free (a);
    } else {
        result = g_strdup_printf ("hsl(%s)", hsl);
    }
    g_free (hsl);
    return result;
}

/* ---- the provider ---- */

static const gchar *const FILTERS[] = {
    "All Types", "Text Only", "Images Only", "Files Only", "Links Only", "Emails Only", "Colors Only", NULL
};

typedef struct {
    Provider parent;
    ClipboardHistory *store;
    int filter;
    gboolean paste_works;
} ClipboardProvider;

static const gchar *
clipboard_scope_title (Provider *p)
{
    return "Clipboard History";
}

static const gchar *
clipboard_scope_placeholder (Provider *p)
{
    return "Type to filter entries…";
}

static gboolean
clipboard_detail_view (Provider *p)
{
    return TRUE;
}

static const gchar *const *
clipboard_filters (Provider *p)
{
    return FILTERS;
}

static void
clipboard_set_filter (Provider *p, int index)
{
    ((ClipboardProvider *) p)->filter = index;
}

static Item *
command_item (ClipboardProvider *self)
{
    Item *item = item_new ("command:clipboard", "Clipboard History");
    const gchar *names[] = { "edit-paste", "edit-paste-symbolic" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, 2);
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    item_add (item, action_opening ("Open Clipboard History", &self->parent));
    return item;
}

static gboolean
matches (ClipEntry *e, gchar **words)
{
    for (gchar **w = words; *w != NULL; w++)
        if (**w != '\0' && strstr (e->folded, *w) == NULL)
            return FALSE;
    return TRUE;
}

static gboolean
passes_filter (ClipboardProvider *self, ClipEntry *e)
{
    switch (self->filter) {
    case 1: return e->kind != CLIP_IMAGE && e->kind != CLIP_FILES;
    case 2: return e->kind == CLIP_IMAGE;
    case 3: return e->kind == CLIP_FILES;
    case 4: return e->kind == CLIP_LINK;
    case 5: return e->kind == CLIP_EMAIL;
    case 6: return e->kind == CLIP_COLOR;
    default: return TRUE;
    }
}

/* query.casefold ().split_set (" \t") */
static gchar **
words_of (const gchar *query)
{
    gchar *folded = g_utf8_casefold (query, -1);
    gchar **words = g_strsplit_set (folded, " \t", -1);
    g_free (folded);
    return words;
}

static Item *make_item (ClipboardProvider *self, ClipEntry *e);

static void
clipboard_search (Provider *p, const gchar *query, GPtrArray *results)
{
    ClipboardProvider *self = (ClipboardProvider *) p;
    double score = fuzzy_score (query, "Clipboard History");
    static const gchar *const words_for[] = { "paste", "copied", "copy" };
    for (gsize i = 0; i < G_N_ELEMENTS (words_for); i++)
        score = MAX (score, 0.8 * fuzzy_score (query, words_for[i]));
    if (score > 0) {
        Item *item = command_item (self);
        item->score = score;
        g_ptr_array_add (results, item);
    }

    /* Copied things that match, under their own header above the
     * web searches (not mixed into "Results": they'd crowd out apps). */
    if (g_utf8_strlen (query, -1) < 2)
        return;
    gchar **words = words_of (query);
    int found = 0;
    for (guint i = 0; i < self->store->entries->len && found < 3; i++) {
        ClipEntry *e = g_ptr_array_index (self->store->entries, i);
        if (e->kind == CLIP_IMAGE || !matches (e, words))
            continue;
        Item *item = make_item (self, e);
        item->group = GROUP_FALLBACK;
        item_set (&item->section, "Clipboard History");
        gchar *when = friendly_time (e->time);
        item_set (&item->accessory, when);
        g_free (when);
        item->score = 2 - found * 0.01;
        g_ptr_array_add (results, item);
        found++;
    }
    g_strfreev (words);
}

static Item *
clipboard_lookup (Provider *p, const gchar *id)
{
    return g_strcmp0 (id, "command:clipboard") == 0 ? command_item ((ClipboardProvider *) p) : NULL;
}

static void
clipboard_search_scope (Provider *p, const gchar *query, GPtrArray *results)
{
    ClipboardProvider *self = (ClipboardProvider *) p;
    gchar **words = words_of (query);
    /* Pinned first, then newest first. */
    for (int pass = 0; pass < 2; pass++) {
        for (guint i = 0; i < self->store->entries->len; i++) {
            ClipEntry *e = g_ptr_array_index (self->store->entries, i);
            if (e->pinned != (pass == 0) || !passes_filter (self, e) || !matches (e, words))
                continue;
            g_ptr_array_add (results, make_item (self, e));
        }
    }
    g_strfreev (words);
}

static void
clipboard_browse_scope (Provider *p, GPtrArray *results)
{
    clipboard_search_scope (p, "", results);
}

/* ---- an entry's title, icon and actions ---- */

static gchar *
title_of (ClipEntry *e)
{
    switch (e->kind) {
    case CLIP_IMAGE:
        return g_strdup_printf ("Image (%d×%d)", e->width, e->height);
    case CLIP_FILES: {
        gchar **uris = g_strsplit (e->text, "\n", -1);
        guint n = g_strv_length (uris);
        GFile *file = g_file_new_for_uri (uris[0]);
        gchar *name = g_file_get_basename (file);
        g_object_unref (file);
        if (name == NULL)
            name = g_strdup (uris[0]);
        gchar *title = n == 1 ? g_strdup (name) : g_strdup_printf ("%s and %u more", name, n - 1);
        g_free (name);
        g_strfreev (uris);
        return title;
    }
    default: {
        /* The first line with something on it (without splitting a
         * long text into all its lines). */
        gsize length = strlen (e->text);
        gsize start = 0;
        while (start < length) {
            const gchar *nl = strchr (e->text + start, '\n');
            gsize end = nl != NULL ? (gsize) (nl - e->text) : length;
            gchar *t = g_strstrip (g_strndup (e->text + start, MIN (end - start, 1200)));
            if (*t != '\0') {
                if (g_utf8_strlen (t, -1) > 200)
                    *g_utf8_offset_to_pointer (t, 200) = '\0';
                return t;
            }
            g_free (t);
            start = end + 1;
        }
        return g_strdup (e->text);
    }
    }
}

static GIcon *
themed (const gchar *a, const gchar *b)
{
    const gchar *names[] = { a, b };
    return g_themed_icon_new_from_names ((gchar **) names, 2);
}

/* A new ref. */
static GIcon *
icon_of (ClipEntry *e)
{
    switch (e->kind) {
    case CLIP_COLOR: {
        GdkRGBA c;
        parse_color (e->text, &c);
        return G_ICON (swatch (&c, 20, 3));
    }
    case CLIP_LINK:
        return themed ("insert-link-symbolic", "web-browser-symbolic");
    case CLIP_EMAIL:
        return themed ("mail-unread-symbolic", "mail-send-symbolic");
    case CLIP_IMAGE:
        return themed ("image-x-generic-symbolic", "image-x-generic");
    case CLIP_FILES: {
        const gchar *nl = strchr (e->text, '\n');
        gchar *first = nl != NULL ? g_strndup (e->text, nl - e->text) : g_strdup (e->text);
        GFile *file = g_file_new_for_uri (first);
        g_free (first);
        gchar *path = g_file_get_path (file);
        gboolean is_dir = g_file_test (path != NULL ? path : "", G_FILE_TEST_IS_DIR);
        g_free (path);
        GIcon *icon;
        if (is_dir) {
            icon = themed ("folder-symbolic", "folder");
        } else {
            gboolean uncertain;
            gchar *basename = g_file_get_basename (file);
            gchar *type = g_content_type_guess (basename, NULL, 0, &uncertain);
            icon = g_content_type_get_symbolic_icon (type);
            g_free (type);
            g_free (basename);
        }
        g_object_unref (file);
        return icon;
    }
    default:
        return themed ("insert-text-symbolic", "text-x-generic-symbolic");
    }
}

static GFileInfo *
file_info (const gchar *path)
{
    GFile *file = g_file_new_for_path (path);
    GFileInfo *info = g_file_query_info (file, "standard::size,standard::type", G_FILE_QUERY_INFO_NONE,
                                         NULL, NULL);
    g_object_unref (file);
    return info;
}

static void
add_app_row (GtkWidget *d, const gchar *app)
{
    if (app == NULL)
        return;
    GDesktopAppInfo *info = g_desktop_app_info_new (app);
    if (info != NULL) {
        detail_view_add_row (d, "Application", g_app_info_get_display_name (G_APP_INFO (info)),
                             g_app_info_get_icon (G_APP_INFO (info)));
        g_object_unref (info);
    } else {
        detail_view_add_row (d, "Application", app, NULL);
    }
}

/* The words of text.split_set (" \t\n\r") that aren't empty. */
static int
count_words (const gchar *text)
{
    int n = 0;
    gboolean in_word = FALSE;
    for (const gchar *p = text; *p != '\0'; p++) {
        gboolean sep = *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r';
        if (!sep && !in_word)
            n++;
        in_word = !sep;
    }
    return n;
}

/* The URI of a link (www.x.org → https://www.x.org). */
static gchar *
link_uri (ClipEntry *e)
{
    gchar *uri = g_strstrip (g_strdup (e->text));
    if (strstr (uri, "://") == NULL) {
        gchar *full = g_strconcat ("https://", uri, NULL);
        g_free (uri);
        uri = full;
    }
    return uri;
}

/* item.detail: data is a ClipEntry. */
static GtkWidget *
detail (gpointer data)
{
    ClipEntry *e = data;
    ClipboardHistory *store = instance;
    GtkWidget *d = detail_view_new ();
    switch (e->kind) {
    case CLIP_IMAGE: {
        gchar *path = image_path (store, e);
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file (path, NULL);
        if (pixbuf != NULL) {
            detail_view_set_image (d, pixbuf);
            g_object_unref (pixbuf);
        } else {
            gchar *text = g_strconcat ("The image is missing:\n", path, NULL);
            detail_view_set_text (d, text, FALSE);
            g_free (text);
        }
        g_free (path);
        break;
    }
    case CLIP_COLOR: {
        GdkRGBA c;
        parse_color (e->text, &c);
        GdkPixbuf *pixbuf = swatch (&c, 120, 6);
        GtkWidget *image = gtk_image_new_from_pixbuf (pixbuf);
        g_object_unref (pixbuf);
        gtk_widget_set_valign (image, GTK_ALIGN_CENTER);
        gtk_widget_set_vexpand (image, TRUE);
        detail_view_set_preview (d, image);
        break;
    }
    case CLIP_FILES: {
        gchar **uris = g_strsplit (e->text, "\n", -1);
        guint n = g_strv_length (uris);
        gchar **paths = g_new0 (gchar *, n + 1);
        for (guint i = 0; i < n; i++) {
            GFile *file = g_file_new_for_uri (uris[i]);
            gchar *path = g_file_get_path (file);
            paths[i] = tilde_path (path != NULL ? path : uris[i]);
            g_free (path);
            g_object_unref (file);
        }
        gchar *text = g_strjoinv ("\n", paths);
        detail_view_set_text (d, text, TRUE);
        g_free (text);
        g_strfreev (paths);
        g_strfreev (uris);
        break;
    }
    default:
        detail_view_set_text (d, e->text, e->kind == CLIP_TEXT);
        break;
    }

    add_app_row (d, e->app);
    detail_view_add_row (d, "Content type", kind_label (e->kind), NULL);
    switch (e->kind) {
    case CLIP_IMAGE: {
        gchar *dimensions = g_strdup_printf ("%d×%d", e->width, e->height);
        detail_view_add_row (d, "Dimensions", dimensions, NULL);
        g_free (dimensions);
        gchar *path = image_path (store, e);
        GFileInfo *info = file_info (path);
        g_free (path);
        if (info != NULL) {
            gchar *size = human_size (g_file_info_get_size (info));
            detail_view_add_row (d, "Image size", size, NULL);
            g_free (size);
            g_object_unref (info);
        }
        break;
    }
    case CLIP_COLOR: {
        GdkRGBA c;
        parse_color (e->text, &c);
        gchar *hex = to_hex (&c), *rgb = to_rgb (&c), *hsl = to_hsl (&c);
        detail_view_add_row (d, "HEX", hex, NULL);
        detail_view_add_row (d, "RGB", rgb, NULL);
        detail_view_add_row (d, "HSL", hsl, NULL);
        g_free (hex);
        g_free (rgb);
        g_free (hsl);
        break;
    }
    case CLIP_FILES: {
        gchar **uris = g_strsplit (e->text, "\n", -1);
        guint n = g_strv_length (uris);
        if (n == 1) {
            GFile *file = g_file_new_for_uri (uris[0]);
            gchar *path = g_file_get_path (file);
            GFileInfo *info = file_info (path != NULL ? path : "");
            if (info != NULL && g_file_info_get_file_type (info) != G_FILE_TYPE_DIRECTORY) {
                gchar *size = human_size (g_file_info_get_size (info));
                detail_view_add_row (d, "Size", size, NULL);
                g_free (size);
            }
            g_clear_object (&info);
            g_free (path);
            g_object_unref (file);
        } else {
            gchar *count = g_strdup_printf ("%u", n);
            detail_view_add_row (d, "Files", count, NULL);
            g_free (count);
        }
        g_strfreev (uris);
        break;
    }
    case CLIP_LINK: {
        gchar *uri = link_uri (e);
        GUri *parsed = g_uri_parse (uri, G_URI_FLAGS_NONE, NULL);
        if (parsed != NULL) {
            detail_view_add_row (d, "Site", g_uri_get_host (parsed), NULL);
            g_uri_unref (parsed);
        }
        g_free (uri);
        break;
    }
    default: {
        gchar *chars = g_strdup_printf ("%ld", g_utf8_strlen (e->text, -1));
        gchar *words = g_strdup_printf ("%d", count_words (e->text));
        detail_view_add_row (d, "Characters", chars, NULL);
        detail_view_add_row (d, "Words", words, NULL);
        g_free (chars);
        g_free (words);
        break;
    }
    }
    gchar *when = friendly_time (e->time);
    detail_view_add_row (d, "Copied", when, NULL);
    g_free (when);
    gtk_widget_show_all (d);
    return d;
}

/* Actions on an entry: data is a ClipEntry ref. */

static gboolean
paste_entry (gpointer data, GError **error)
{
    history_copy (instance, data);
    paste_soon ();
    return TRUE;
}

static gboolean
copy_entry (gpointer data, GError **error)
{
    history_copy (instance, data);
    return TRUE;
}

static gboolean
toggle_pinned (gpointer data, GError **error)
{
    ClipEntry *e = data;
    history_set_pinned (instance, e, !e->pinned);
    return TRUE;
}

static gboolean
delete_entry (gpointer data, GError **error)
{
    history_remove (instance, data);
    return TRUE;
}

static gboolean
delete_unpinned (gpointer data, GError **error)
{
    history_clear_unpinned (instance);
    return TRUE;
}

/* Actions on a string (a URI, a path or a colour's text): data is that string. */

static gboolean
open_one (gpointer data, GError **error)
{
    return open_uri (data, error);
}

static gboolean
open_path (gpointer data, GError **error)
{
    GFile *file = g_file_new_for_path (data);
    gchar *uri = g_file_get_uri (file);
    gboolean ok = open_uri (uri, error);
    g_free (uri);
    g_object_unref (file);
    return ok;
}

static gboolean
copy_string (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

/* Actions on files: data is a NULL-terminated array of URIs. */

static gboolean
open_all (gpointer data, GError **error)
{
    for (gchar **u = data; *u != NULL; u++)
        if (!open_uri (*u, error))
            return FALSE;
    return TRUE;
}

static gboolean
show_files (gpointer data, GError **error)
{
    return show_in_folder ((const gchar *const *) data, error);
}

static Item *
make_item (ClipboardProvider *self, ClipEntry *e)
{
    if (e->title == NULL)
        e->title = title_of (e);
    if (e->icon == NULL)
        e->icon = icon_of (e);
    gchar *id = g_strconcat ("clip:", e->id, NULL);
    Item *item = item_new (id, e->title);
    g_free (id);
    item_set (&item->section, e->pinned ? "Pinned" : date_section (e->time));
    item->customizable = FALSE;
    item->remember = FALSE;
    item_set_icon (item, e->icon);
    item_set_detail (item, detail, clip_entry_ref (e), clip_entry_unref);

    if (self->paste_works)
        item_add (item, action_new ("Paste to Active App", paste_entry, clip_entry_ref (e), clip_entry_unref));
    item_add (item, action_new ("Copy to Clipboard", copy_entry, clip_entry_ref (e), clip_entry_unref));
    switch (e->kind) {
    case CLIP_LINK:
        item_add (item, action_with_shortcut (action_new ("Open in Browser", open_one, link_uri (e), g_free),
                                              GDK_KEY_o, GDK_CONTROL_MASK));
        break;
    case CLIP_EMAIL: {
        gchar *address = g_strstrip (g_strdup (e->text));
        gchar *uri = g_str_has_prefix (address, "mailto:") ? g_strdup (address)
                                                            : g_strconcat ("mailto:", address, NULL);
        g_free (address);
        item_add (item, action_with_shortcut (action_new ("Send Email", open_one, uri, g_free),
                                              GDK_KEY_o, GDK_CONTROL_MASK));
        break;
    }
    case CLIP_FILES:
        item_add (item, action_with_shortcut (action_new ("Open", open_all, g_strsplit (e->text, "\n", -1),
                                                          (GDestroyNotify) g_strfreev),
                                              GDK_KEY_o, GDK_CONTROL_MASK));
        item_add (item, action_with_shortcut (action_new ("Show in Folder", show_files,
                                                          g_strsplit (e->text, "\n", -1),
                                                          (GDestroyNotify) g_strfreev),
                                              GDK_KEY_o, GDK_CONTROL_MASK | GDK_SHIFT_MASK));
        break;
    case CLIP_IMAGE:
        item_add (item, action_with_shortcut (action_new ("Open in Image Viewer", open_path,
                                                          image_path (self->store, e), g_free),
                                              GDK_KEY_o, GDK_CONTROL_MASK));
        break;
    case CLIP_COLOR: {
        GdkRGBA c;
        parse_color (e->text, &c);
        item_add (item, action_new ("Copy as HEX", copy_string, to_hex (&c), g_free));
        item_add (item, action_new ("Copy as RGB", copy_string, to_rgb (&c), g_free));
        item_add (item, action_new ("Copy as HSL", copy_string, to_hsl (&c), g_free));
        break;
    }
    default:
        break;
    }
    item_add (item, action_with_shortcut (
        action_staying_open (action_new (e->pinned ? "Unpin Entry" : "Pin Entry", toggle_pinned,
                                         clip_entry_ref (e), clip_entry_unref)),
        GDK_KEY_p, GDK_CONTROL_MASK | GDK_SHIFT_MASK));
    item_add (item, action_with_shortcut (
        action_staying_open (action_new ("Delete Entry", delete_entry, clip_entry_ref (e), clip_entry_unref)),
        GDK_KEY_x, GDK_CONTROL_MASK));
    item_add (item, action_with_shortcut (
        action_confirmed (action_staying_open (action_new ("Delete All Unpinned Entries", delete_unpinned,
                                                           NULL, NULL))),
        GDK_KEY_x, GDK_CONTROL_MASK | GDK_SHIFT_MASK));
    return item;
}

static const ProviderClass clipboard_class = {
    .search = clipboard_search,
    .lookup = clipboard_lookup,
    .scope_title = clipboard_scope_title,
    .scope_placeholder = clipboard_scope_placeholder,
    .search_scope = clipboard_search_scope,
    .browse_scope = clipboard_browse_scope,
    .detail_view = clipboard_detail_view,
    .filters = clipboard_filters,
    .set_filter = clipboard_set_filter,
};

Provider *
clipboard_provider_new (void)
{
    ClipboardProvider *self = g_new0 (ClipboardProvider, 1);
    self->parent.klass = &clipboard_class;
    self->paste_works = can_paste ();
    self->store = history_get_default ();
    return &self->parent;
}
