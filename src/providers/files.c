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

/* File Search: the launcher's own index of the home folder, kept in
 * memory. The first time File Search opens, a thread walks the tree
 * (skipping hidden folders and build clutter); file monitors on every
 * indexed folder then keep the index up to date in place, so results
 * stay live without a database. Searching matches file names; a query
 * with "/" matches the path. */
#include <string.h>
#include "koi-launcher.h"

/* One indexed file. Reference counted (atomic: made on the walking
 * thread, then only used on the main thread). */
typedef struct {
    gchar *path;
    gchar *name;
    gchar *folded_name;   /* NULL for files that aren't from the index */
    gboolean is_dir;
    gint64 mtime;
    /* Set while searching. */
    double score;
} IndexedFile;

static IndexedFile *
indexed_file_new (void)
{
    return g_atomic_rc_box_new0 (IndexedFile);
}

static IndexedFile *
indexed_file_ref (IndexedFile *f)
{
    return g_atomic_rc_box_acquire (f);
}

static void
indexed_file_clear (gpointer data)
{
    IndexedFile *f = data;
    g_free (f->path);
    g_free (f->name);
    g_free (f->folded_name);
}

static void
indexed_file_unref (gpointer f)
{
    g_atomic_rc_box_release_full (f, indexed_file_clear);
}

/* ---- the index (a singleton) ---- */

/* A home this big is unusual; past it, results are partial. */
#define MAX_FILES 100000
#define MAX_MONITORS 4000
static const gchar *const SKIP[] = {
    "node_modules", "__pycache__", "site-packages", "venv", ".venv", "target",
    "snap", "lost+found", NULL
};
#define ATTRIBUTES "standard::name,standard::type,standard::is-hidden,standard::is-backup,time::modified"

/* A file is in the index only if its folder is (or is the home). */
typedef struct {
    GPtrArray *files;        /* of IndexedFile, owned */
    GHashTable *by_path;     /* path → IndexedFile in files */
    gboolean started;
    gboolean ready;          /* the first walk is done */
    GHashTable *monitors;    /* folder path → GFileMonitor */
    gboolean walking;
    GQueue *to_walk;         /* folders (gchar*) waiting for the thread */
    GHashTable *changed;     /* paths made, deleted or moved since the last update */
    GHashTable *touched;     /* paths whose contents or times changed */
    guint pending;
    Provider *provider;      /* told when the first walk is done */
} FileIndex;

static FileIndex *file_index = NULL;

/* What one walk hands from its thread to the main thread. */
typedef struct {
    gchar *root;
    GPtrArray *found;        /* of IndexedFile */
    GPtrArray *dirs;         /* of gchar* */
    guint limit;             /* the most files it may find */
} Scan;

static gboolean
in_list (const gchar *const *list, const gchar *s)
{
    for (; *list != NULL; list++)
        if (strcmp (*list, s) == 0)
            return TRUE;
    return FALSE;
}

/* The entry of that folder, or NULL if it's left out. Any thread. */
static IndexedFile *
indexed_file_from_info (const gchar *dir, GFileInfo *info)
{
    const gchar *name = g_file_info_get_name (info);
    if (g_file_info_get_is_hidden (info) || g_file_info_get_is_backup (info) || in_list (SKIP, name))
        return NULL;
    IndexedFile *f = indexed_file_new ();
    f->path = g_build_filename (dir, name, NULL);
    f->name = g_strdup (name);
    f->folded_name = g_utf8_casefold (name, -1);
    f->is_dir = g_file_info_get_file_type (info) == G_FILE_TYPE_DIRECTORY;
    f->mtime = (gint64) g_file_info_get_attribute_uint64 (info, "time::modified");
    return f;
}

/* Runs on the walking thread: touches nothing but its arguments. Finds
 * what is below root, not root itself. */
static void
walk (const gchar *root, GPtrArray *found, GPtrArray *dirs, guint limit)
{
    GQueue *queue = g_queue_new ();
    g_queue_push_tail (queue, g_strdup (root));
    while (!g_queue_is_empty (queue) && found->len < limit) {
        gchar *dir = g_queue_pop_head (queue);
        GFile *file = g_file_new_for_path (dir);
        GFileEnumerator *e = g_file_enumerate_children (file, ATTRIBUTES, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
                                                        NULL, NULL);
        g_object_unref (file);
        /* Unreadable folder: skip it. */
        if (e != NULL) {
            GFileInfo *info;
            while ((info = g_file_enumerator_next_file (e, NULL, NULL)) != NULL) {
                IndexedFile *f = indexed_file_from_info (dir, info);
                g_object_unref (info);
                if (f == NULL)
                    continue;
                g_ptr_array_add (found, f);
                if (f->is_dir) {
                    g_queue_push_tail (queue, g_strdup (f->path));
                    g_ptr_array_add (dirs, g_strdup (f->path));
                }
            }
            g_object_unref (e);
        }
        g_free (dir);
    }
    g_queue_free_full (queue, g_free);
}

static gboolean
is_indexed_dir (FileIndex *self, const gchar *path)
{
    if (strcmp (path, g_get_home_dir ()) == 0)
        return TRUE;
    IndexedFile *f = g_hash_table_lookup (self->by_path, path);
    return f != NULL && f->is_dir;
}

/* Takes the ref. FALSE if it wasn't added: full, already there, or its
 * folder isn't indexed. */
static gboolean
add_file (FileIndex *self, IndexedFile *f)
{
    gchar *dir = g_path_get_dirname (f->path);
    gboolean ok = self->files->len < MAX_FILES && !g_hash_table_contains (self->by_path, f->path)
                  && is_indexed_dir (self, dir);
    g_free (dir);
    if (!ok) {
        indexed_file_unref (f);
        return FALSE;
    }
    g_ptr_array_add (self->files, f);
    g_hash_table_insert (self->by_path, f->path, f);
    return TRUE;
}

static void schedule_update (FileIndex *self);

static void
note_change (GHashTable *paths, GFile *file)
{
    gchar *path = file != NULL ? g_file_get_path (file) : NULL;
    if (path != NULL)
        g_hash_table_add (paths, path);
}

static void
monitor_changed (GFileMonitor *monitor, GFile *file, GFile *other, GFileMonitorEvent event, gpointer data)
{
    FileIndex *self = data;
    switch (event) {
    case G_FILE_MONITOR_EVENT_CREATED:
    case G_FILE_MONITOR_EVENT_DELETED:
    case G_FILE_MONITOR_EVENT_MOVED_IN:
    case G_FILE_MONITOR_EVENT_MOVED_OUT:
    case G_FILE_MONITOR_EVENT_RENAMED: {
        note_change (self->changed, file);
        if (event == G_FILE_MONITOR_EVENT_RENAMED)
            note_change (self->changed, other);
        /* The folder it's in changed too (its time). */
        GFile *parent = g_file_get_parent (file);
        note_change (self->touched, parent);
        g_clear_object (&parent);
        break;
    }
    /* Once after a write, not for every part of it (CHANGED). */
    case G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT:
    case G_FILE_MONITOR_EVENT_ATTRIBUTE_CHANGED:
        note_change (self->touched, file);
        break;
    default:
        return;
    }
    schedule_update (self);
}

/* Monitors are made here, on the main thread, so they report to it. */
static void
watch (FileIndex *self, const gchar *dir)
{
    if (g_hash_table_size (self->monitors) >= MAX_MONITORS || g_hash_table_contains (self->monitors, dir)
        || !is_indexed_dir (self, dir))
        return;
    GFile *file = g_file_new_for_path (dir);
    GFileMonitor *monitor = g_file_monitor_directory (file, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
    g_object_unref (file);
    if (monitor == NULL)
        return;
    g_signal_connect (monitor, "changed", G_CALLBACK (monitor_changed), self);
    g_hash_table_insert (self->monitors, g_strdup (dir), monitor);
}

static void
unwatch (FileIndex *self, const gchar *dir)
{
    GFileMonitor *monitor = g_hash_table_lookup (self->monitors, dir);
    if (monitor != NULL) {
        g_file_monitor_cancel (monitor);
        g_hash_table_remove (self->monitors, dir);
    }
}

static gpointer scan_thread (gpointer data);

/* One walk at a time. */
static void
walk_next (FileIndex *self)
{
    if (self->walking || g_queue_is_empty (self->to_walk) || self->files->len >= MAX_FILES)
        return;
    self->walking = TRUE;
    Scan *scan = g_new0 (Scan, 1);
    scan->root = g_queue_pop_head (self->to_walk);
    scan->found = g_ptr_array_new_with_free_func (indexed_file_unref);
    scan->dirs = g_ptr_array_new_with_free_func (g_free);
    scan->limit = MAX_FILES - self->files->len;
    g_thread_unref (g_thread_new ("file-index", scan_thread, scan));
}

/* Back on the main thread once a walk is done. */
static gboolean
scan_done (gpointer data)
{
    Scan *scan = data;
    FileIndex *self = file_index;
    /* Parents come before what is in them, so a folder deleted since
     * keeps out everything that was below it. */
    for (guint i = 0; i < scan->found->len; i++)
        add_file (self, indexed_file_ref (g_ptr_array_index (scan->found, i)));
    for (guint i = 0; i < scan->dirs->len; i++)
        watch (self, g_ptr_array_index (scan->dirs, i));
    self->walking = FALSE;
    gboolean first = !self->ready;
    self->ready = TRUE;
    g_ptr_array_unref (scan->found);
    g_ptr_array_unref (scan->dirs);
    g_free (scan->root);
    g_free (scan);
    walk_next (self);
    if (first && self->provider != NULL)
        provider_changed (self->provider);
    return G_SOURCE_REMOVE;
}

/* The thread owns the Scan until it queues scan_done, which takes it. */
static gpointer
scan_thread (gpointer data)
{
    Scan *scan = data;
    walk (scan->root, scan->found, scan->dirs, scan->limit);
    g_idle_add (scan_done, scan);
    return NULL;
}

/* Under one of paths, or one of them. */
static gboolean
in_or_below (GHashTable *paths, const gchar *path)
{
    if (g_hash_table_contains (paths, path))
        return TRUE;
    gchar *p = g_strdup (path);
    gboolean found = FALSE;
    gchar *slash;
    while (!found && (slash = strrchr (p, '/')) != NULL && slash != p) {
        *slash = '\0';
        found = g_hash_table_contains (paths, p);
    }
    g_free (p);
    return found;
}

/* Drops those paths from the index, and what is below the folders. */
static void
forget (FileIndex *self, GHashTable *paths)
{
    gboolean folders = FALSE;
    GHashTableIter it;
    gpointer path;
    g_hash_table_iter_init (&it, paths);
    while (!folders && g_hash_table_iter_next (&it, &path, NULL))
        folders = is_indexed_dir (self, path);
    GPtrArray *kept = g_ptr_array_new_full (self->files->len, indexed_file_unref);
    for (guint i = 0; i < self->files->len; i++) {
        IndexedFile *f = g_ptr_array_index (self->files, i);
        if (folders ? in_or_below (paths, f->path) : g_hash_table_contains (paths, f->path)) {
            g_hash_table_remove (self->by_path, f->path);
            if (f->is_dir)
                unwatch (self, f->path);
            indexed_file_unref (f);
        } else {
            g_ptr_array_add (kept, f);
        }
    }
    g_ptr_array_set_free_func (self->files, NULL);
    g_ptr_array_unref (self->files);
    self->files = kept;
}

/* Adds what is at path now, if anything: a folder is walked, and watched
 * first so nothing made in it meanwhile is missed. */
static void
look_at (FileIndex *self, const gchar *path)
{
    GFile *file = g_file_new_for_path (path);
    GFileInfo *info = g_file_query_info (file, ATTRIBUTES, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, NULL);
    g_object_unref (file);
    if (info == NULL)
        return;
    gchar *dir = g_path_get_dirname (path);
    IndexedFile *f = indexed_file_from_info (dir, info);
    g_object_unref (info);
    g_free (dir);
    if (f == NULL)
        return;
    gboolean is_dir = f->is_dir;
    if (add_file (self, f) && is_dir) {
        watch (self, path);
        g_queue_push_tail (self->to_walk, g_strdup (path));
        walk_next (self);
    }
}

/* Applies what the monitors saw. */
static gboolean
update (gpointer data)
{
    FileIndex *self = data;
    self->pending = 0;
    GHashTableIter it;
    gpointer path;
    /* Written to or touched: only the time changes. */
    g_hash_table_iter_init (&it, self->touched);
    while (g_hash_table_iter_next (&it, &path, NULL)) {
        IndexedFile *f = g_hash_table_lookup (self->by_path, path);
        if (f == NULL || g_hash_table_contains (self->changed, path))
            continue;
        GFile *file = g_file_new_for_path (path);
        GFileInfo *info = g_file_query_info (file, "time::modified", G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL, NULL);
        g_object_unref (file);
        if (info != NULL) {
            f->mtime = (gint64) g_file_info_get_attribute_uint64 (info, "time::modified");
            g_object_unref (info);
        }
    }
    g_hash_table_remove_all (self->touched);
    /* Made, deleted or moved: forget each, then look again. */
    if (g_hash_table_size (self->changed) > 0) {
        forget (self, self->changed);
        GPtrArray *paths = g_hash_table_get_keys_as_ptr_array (self->changed);
        g_ptr_array_sort (paths, (GCompareFunc) g_strcmp0);
        /* Sorted: a folder made with things in it comes before them. */
        for (guint i = 0; i < paths->len; i++)
            look_at (self, g_ptr_array_index (paths, i));
        g_ptr_array_unref (paths);
        g_hash_table_remove_all (self->changed);
    }
    return G_SOURCE_REMOVE;
}

/* At most once a second: changes usually come several together. */
static void
schedule_update (FileIndex *self)
{
    if (self->pending == 0)
        self->pending = g_timeout_add_seconds (1, update, self);
}

static FileIndex *
file_index_get_default (void)
{
    if (file_index == NULL) {
        file_index = g_new0 (FileIndex, 1);
        file_index->files = g_ptr_array_new_with_free_func (indexed_file_unref);
        file_index->by_path = g_hash_table_new (g_str_hash, g_str_equal);
        file_index->monitors = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_object_unref);
        file_index->to_walk = g_queue_new ();
        file_index->changed = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
        file_index->touched = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    }
    return file_index;
}

/* The first time File Search opens: nothing is walked before. */
static void
file_index_start (FileIndex *self)
{
    if (self->started)
        return;
    self->started = TRUE;
    watch (self, g_get_home_dir ());
    g_queue_push_tail (self->to_walk, g_strdup (g_get_home_dir ()));
    walk_next (self);
}

static void
file_index_forget (FileIndex *self, const gchar *path)
{
    GHashTable *paths = g_hash_table_new (g_str_hash, g_str_equal);
    g_hash_table_add (paths, (gpointer) path);
    forget (self, paths);
    g_hash_table_unref (paths);
}

/* ---- the provider ---- */

static const gchar *const FILTERS[] = {
    "All Kinds", "Folders", "Documents", "Images", "Audio & Video", "Code", NULL
};
#define MAX_RESULTS 60

typedef struct {
    Provider parent;
    FileIndex *index;
    int filter;
} FilesProvider;

static Item *make_item (FilesProvider *self, IndexedFile *f);

static const gchar *
files_scope_title (Provider *p)
{
    return "Search Files";
}

static const gchar *
files_scope_placeholder (Provider *p)
{
    return "Search files and folders in your home…";
}

static gboolean
files_detail_view (Provider *p)
{
    return TRUE;
}

static const gchar *const *
files_filters (Provider *p)
{
    return FILTERS;
}

static void
files_set_filter (Provider *p, int index)
{
    ((FilesProvider *) p)->filter = index;
}

static Item *
command_item (FilesProvider *self)
{
    Item *item = item_new ("command:files", "Search Files");
    const gchar *names[] = { "system-file-manager", "folder-saved-search", "system-search" };
    GIcon *icon = g_themed_icon_new_from_names ((gchar **) names, G_N_ELEMENTS (names));
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set (&item->accessory, "Command");
    item_set (&item->section, "Commands");
    item_add (item, action_opening ("Search Files", (Provider *) self));
    return item;
}

static void
files_search (Provider *p, const gchar *query, GPtrArray *results)
{
    double score = fuzzy_score (query, "Search Files");
    const gchar *words[] = { "find", "files", "documents", "folders" };
    for (guint i = 0; i < G_N_ELEMENTS (words); i++) {
        double word = 0.8 * fuzzy_score (query, words[i]);
        score = MAX (score, word);
    }
    if (score > 0) {
        Item *item = command_item ((FilesProvider *) p);
        item->score = score;
        g_ptr_array_add (results, item);
    }
}

static Item *
files_lookup (Provider *p, const gchar *id)
{
    if (strcmp (id, "command:files") == 0)
        return command_item ((FilesProvider *) p);
    return NULL;
}

static gboolean
passes_filter (FilesProvider *self, IndexedFile *f)
{
    static const gchar *const documents[] = {
        "pdf", "odt", "ods", "odp", "doc", "docx", "xls", "xlsx", "ppt",
        "pptx", "txt", "md", "rtf", "epub", "csv", "tex", NULL
    };
    static const gchar *const images[] = {
        "png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "tif", "tiff",
        "heic", "avif", "xcf", "kra", "ico", NULL
    };
    static const gchar *const media[] = {
        "mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "mp4", "mkv",
        "webm", "avi", "mov", "m4v", NULL
    };
    static const gchar *const code[] = {
        "vala", "c", "h", "cpp", "hpp", "py", "js", "ts", "tsx", "jsx",
        "rs", "go", "java", "kt", "rb", "php", "sh", "lua", "css", "scss", "html", "json", "toml",
        "yaml", "yml", "xml", "sql", "zig", "swift", "cs", "build", "ini", "conf", NULL
    };
    if (self->filter == 0)
        return TRUE;
    if (self->filter == 1)
        return f->is_dir;
    if (f->is_dir)
        return FALSE;
    const gchar *dot = strrchr (f->name, '.');
    gchar *ext = dot != NULL && dot > f->name ? g_utf8_strdown (dot + 1, -1) : g_strdup ("");
    gboolean pass;
    switch (self->filter) {
    case 2:
        pass = in_list (documents, ext);
        break;
    case 3:
        pass = in_list (images, ext);
        break;
    case 4:
        pass = in_list (media, ext);
        break;
    case 5:
        pass = in_list (code, ext);
        break;
    default:
        pass = TRUE;
        break;
    }
    g_free (ext);
    return pass;
}

static gint
by_modified (gconstpointer a, gconstpointer b)
{
    time_t d = gtk_recent_info_get_modified ((GtkRecentInfo *) b) - gtk_recent_info_get_modified ((GtkRecentInfo *) a);
    return d > 0 ? 1 : (d < 0 ? -1 : 0);
}

static gint
by_mtime (gconstpointer pa, gconstpointer pb)
{
    const IndexedFile *a = *(IndexedFile *const *) pa, *b = *(IndexedFile *const *) pb;
    return a->mtime > b->mtime ? -1 : (a->mtime < b->mtime ? 1 : 0);
}

static gint
by_score (gconstpointer pa, gconstpointer pb)
{
    const IndexedFile *a = *(IndexedFile *const *) pa, *b = *(IndexedFile *const *) pb;
    double d = b->score - a->score;
    return d > 0 ? 1 : (d < 0 ? -1 : 0);
}

/* Before typing: files used recently (GTK's recent list), then what
 * changed lately in the index. */
static void
files_browse_scope (Provider *p, GPtrArray *results)
{
    FilesProvider *self = (FilesProvider *) p;
    file_index_start (self->index);
    GHashTable *seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
    GList *recent = gtk_recent_manager_get_items (gtk_recent_manager_get_default ());
    recent = g_list_sort (recent, by_modified);
    for (GList *l = recent; l != NULL; l = l->next) {
        GtkRecentInfo *info = l->data;
        if (results->len >= 20)
            break;
        if (!gtk_recent_info_is_local (info) || !gtk_recent_info_exists (info))
            continue;
        GFile *file = g_file_new_for_uri (gtk_recent_info_get_uri (info));
        gchar *path = g_file_get_path (file);
        g_object_unref (file);
        if (path == NULL || g_hash_table_contains (seen, path)) {
            g_free (path);
            continue;
        }
        IndexedFile *f = indexed_file_new ();
        f->path = path;
        f->name = g_path_get_basename (path);
        f->is_dir = g_file_test (path, G_FILE_TEST_IS_DIR);
        f->mtime = gtk_recent_info_get_modified (info);
        if (!passes_filter (self, f)) {
            indexed_file_unref (f);
            continue;
        }
        g_hash_table_add (seen, g_strdup (path));
        Item *item = make_item (self, f);
        item_set (&item->section, "Recent Files");
        g_ptr_array_add (results, item);
        indexed_file_unref (f);
    }
    g_list_free_full (recent, (GDestroyNotify) gtk_recent_info_unref);

    /* Only in the user's own folders: elsewhere it's mostly programs
     * writing their state. */
    GPtrArray *places = g_ptr_array_new_with_free_func (g_free);
    const GUserDirectory dirs[] = {
        G_USER_DIRECTORY_DESKTOP, G_USER_DIRECTORY_DOCUMENTS, G_USER_DIRECTORY_DOWNLOAD,
        G_USER_DIRECTORY_MUSIC, G_USER_DIRECTORY_PICTURES, G_USER_DIRECTORY_VIDEOS
    };
    for (guint i = 0; i < G_N_ELEMENTS (dirs); i++) {
        const gchar *dir = g_get_user_special_dir (dirs[i]);
        if (dir != NULL && g_strcmp0 (dir, g_get_home_dir ()) != 0)
            g_ptr_array_add (places, g_strconcat (dir, "/", NULL));
    }
    GPtrArray *changed = g_ptr_array_new ();   /* not refs: the index keeps them */
    GPtrArray *files = self->index->files;
    for (guint i = 0; i < files->len; i++) {
        IndexedFile *f = g_ptr_array_index (files, i);
        if (f->is_dir || !passes_filter (self, f) || g_hash_table_contains (seen, f->path))
            continue;
        for (guint j = 0; j < places->len; j++)
            if (g_str_has_prefix (f->path, g_ptr_array_index (places, j))) {
                g_ptr_array_add (changed, f);
                break;
            }
    }
    g_ptr_array_sort (changed, by_mtime);
    for (guint i = 0; i < changed->len && i < 30; i++) {
        Item *item = make_item (self, g_ptr_array_index (changed, i));
        item_set (&item->section, "Recently Changed");
        g_ptr_array_add (results, item);
    }
    g_ptr_array_unref (changed);
    g_ptr_array_unref (places);
    g_hash_table_unref (seen);
}

/* Number of parts the path splits into at "/" (as g_strsplit counts them). */
static int
path_parts (const gchar *path)
{
    int n = 1;
    for (const gchar *c = path; *c != '\0'; c++)
        if (*c == '/')
            n++;
    return n;
}

static void
files_search_scope (Provider *p, const gchar *query, GPtrArray *results)
{
    FilesProvider *self = (FilesProvider *) p;
    file_index_start (self->index);
    GPtrArray *files = self->index->files;
    gchar *q = g_utf8_casefold (query, -1);
    gboolean by_path = strchr (q, '/') != NULL;
    GPtrArray *scored = g_ptr_array_new ();   /* not refs: the index keeps them */
    /* Subsequence matching over a huge index would lag: big homes get
     * substring matching only. */
    gboolean loose = files->len < 60000;
    for (guint i = 0; i < files->len; i++) {
        IndexedFile *f = g_ptr_array_index (files, i);
        double s;
        if (by_path) {
            gchar *tilde = tilde_path (f->path);
            gchar *path = g_utf8_casefold (tilde, -1);
            s = strstr (path, q) != NULL ? (g_str_has_suffix (path, q) ? 0.9 : 0.7) : 0;
            g_free (path);
            g_free (tilde);
        } else if (loose) {
            s = fuzzy_score_folded (q, f->folded_name);
        } else {
            s = strstr (f->folded_name, q) != NULL ? (g_str_has_prefix (f->folded_name, q) ? 0.9 : 0.7) : 0;
        }
        if (s < 0.3 || !passes_filter (self, f))
            continue;
        /* Recently changed and shallow paths first among equals. */
        double age_days = (g_get_real_time () / 1000000 - f->mtime) / 86400.0;
        s += 0.05 / (1 + age_days / 30) - 0.004 * path_parts (f->path);
        f->score = s;
        g_ptr_array_add (scored, f);
    }
    g_ptr_array_sort (scored, by_score);
    for (guint i = 0; i < scored->len && i < MAX_RESULTS; i++) {
        Item *item = make_item (self, g_ptr_array_index (scored, i));
        item_set (&item->section, "Files");
        g_ptr_array_add (results, item);
    }
    g_ptr_array_unref (scored);
    g_free (q);
}

static const gchar *
special_folder_icon (const gchar *path)
{
    static const GUserDirectory dirs[] = {
        G_USER_DIRECTORY_DESKTOP, G_USER_DIRECTORY_DOCUMENTS, G_USER_DIRECTORY_DOWNLOAD, G_USER_DIRECTORY_MUSIC,
        G_USER_DIRECTORY_PICTURES, G_USER_DIRECTORY_PUBLIC_SHARE, G_USER_DIRECTORY_TEMPLATES, G_USER_DIRECTORY_VIDEOS
    };
    static const gchar *const icons[] = {
        "user-desktop", "folder-documents", "folder-download", "folder-music",
        "folder-pictures", "folder-publicshare", "folder-templates", "folder-videos"
    };
    for (guint i = 0; i < G_N_ELEMENTS (dirs); i++)
        if (g_strcmp0 (g_get_user_special_dir (dirs[i]), path) == 0)
            return icons[i];
    return NULL;
}

/* A new ref. */
static GIcon *
icon_for (IndexedFile *f)
{
    if (f->is_dir) {
        const gchar *special = special_folder_icon (f->path);
        const gchar *names[] = { special != NULL ? special : "folder", "folder" };
        return g_themed_icon_new_from_names ((gchar **) names, 2);
    }
    gboolean uncertain;
    gchar *type = g_content_type_guess (f->name, NULL, 0, &uncertain);
    GIcon *icon = g_content_type_get_icon (type);
    g_free (type);
    return icon;
}

static gboolean
preview_image (GtkWidget *d, const gchar *path)
{
    /* Load small: a 50-megapixel photo would take a while. */
    GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file_at_scale (path, 330, 220, TRUE, NULL);
    if (pixbuf == NULL)
        return FALSE;
    detail_view_set_image (d, pixbuf);
    g_object_unref (pixbuf);
    return TRUE;
}

/* The first lines of a text file. */
gchar *
file_text_head (GFile *file)
{
    GFileInputStream *in = g_file_read (file, NULL, NULL);
    if (in == NULL)
        return g_strdup ("");
    GDataInputStream *stream = g_data_input_stream_new (G_INPUT_STREAM (in));
    g_object_unref (in);
    GString *b = g_string_new (NULL);
    for (int i = 0; i < 60; i++) {
        GError *error = NULL;
        gchar *line = g_data_input_stream_read_line_utf8 (stream, NULL, NULL, &error);
        if (error != NULL) {
            g_error_free (error);
            g_object_unref (stream);
            g_string_free (b, TRUE);
            return g_strdup ("");
        }
        if (line == NULL)
            break;
        if (g_utf8_strlen (line, -1) > 400)
            g_string_append_len (b, line, utf8_cut (line, 300) - line);
        else
            g_string_append (b, line);
        g_string_append_c (b, '\n');
        g_free (line);
    }
    g_object_unref (stream);
    return g_string_free (b, FALSE);
}

static gint
by_collation (gconstpointer a, gconstpointer b)
{
    return g_utf8_collate (*(const gchar *const *) a, *(const gchar *const *) b);
}

static gchar *
folder_listing (GFile *dir)
{
    GPtrArray *names = g_ptr_array_new_with_free_func (g_free);
    int total = 0;
    GError *error = NULL;
    GFileEnumerator *e = g_file_enumerate_children (dir, "standard::name,standard::type,standard::is-hidden",
                                                    G_FILE_QUERY_INFO_NONE, NULL, &error);
    if (e != NULL) {
        GFileInfo *info;
        while ((info = g_file_enumerator_next_file (e, NULL, &error)) != NULL) {
            if (!g_file_info_get_is_hidden (info)) {
                total++;
                if (names->len < 200)
                    g_ptr_array_add (names, g_strconcat (g_file_info_get_name (info),
                                                         g_file_info_get_file_type (info) == G_FILE_TYPE_DIRECTORY
                                                             ? "/" : "",
                                                         NULL));
            }
            g_object_unref (info);
        }
        g_object_unref (e);
    }
    if (error != NULL) {
        gchar *message = g_strdup (error->message);
        g_error_free (error);
        g_ptr_array_unref (names);
        return message;
    }
    if (total == 0) {
        g_ptr_array_unref (names);
        return g_strdup ("Empty folder");
    }
    g_ptr_array_sort (names, by_collation);
    GString *b = g_string_new (NULL);
    for (guint i = 0; i < names->len; i++) {
        g_string_append (b, g_ptr_array_index (names, i));
        g_string_append_c (b, '\n');
    }
    if ((guint) total > names->len)
        g_string_append_printf (b, "… %d more\n", total - (int) names->len);
    g_ptr_array_unref (names);
    return g_string_free (b, FALSE);
}

/* data: the IndexedFile. */
static GtkWidget *
detail (gpointer data)
{
    IndexedFile *f = data;
    GtkWidget *d = detail_view_new ();
    GFile *file = g_file_new_for_path (f->path);
    GFileInfo *info = g_file_query_info (file, "standard::*,time::modified,time::created,unix::mode",
                                         G_FILE_QUERY_INFO_NONE, NULL, NULL);
    const gchar *type = info != NULL ? g_file_info_get_content_type (info) : NULL;
    goffset size = info != NULL ? g_file_info_get_size (info) : 0;

    if (f->is_dir) {
        gchar *listing = folder_listing (file);
        detail_view_set_text (d, listing, FALSE);
        g_free (listing);
    } else if (type != NULL && g_content_type_is_a (type, "image/*") && size < 40 * 1024 * 1024
               && preview_image (d, f->path)) {
        /* shown */
    } else if (type != NULL && g_content_type_is_a (type, "text/plain") && size < 4 * 1024 * 1024) {
        gchar *text = file_text_head (file);
        detail_view_set_text (d, text, TRUE);
        g_free (text);
    } else {
        GIcon *icon = info != NULL && g_file_info_get_icon (info) != NULL
            ? g_object_ref (g_file_info_get_icon (info)) : icon_for (f);
        detail_view_set_icon (d, icon);
        g_object_unref (icon);
    }

    detail_view_add_row (d, "Name", f->name, NULL);
    gchar *dirname = g_path_get_dirname (f->path);
    gchar *where = tilde_path (dirname);
    detail_view_add_row (d, "Where", where, NULL);
    g_free (where);
    g_free (dirname);
    if (type != NULL) {
        gchar *kind = g_content_type_get_description (type);
        detail_view_add_row (d, "Kind", kind, NULL);
        g_free (kind);
    }
    if (!f->is_dir && info != NULL) {
        gchar *human = human_size (size);
        detail_view_add_row (d, "Size", human, NULL);
        g_free (human);
    }
    if (info != NULL) {
        GDateTime *modified = g_file_info_get_modification_date_time (info);
        if (modified != NULL) {
            gchar *when = friendly_time (g_date_time_to_unix (modified));
            detail_view_add_row (d, "Modified", when, NULL);
            g_free (when);
            g_date_time_unref (modified);
        }
        GDateTime *created = g_file_info_get_creation_date_time (info);
        if (created != NULL) {
            gchar *when = friendly_time (g_date_time_to_unix (created));
            detail_view_add_row (d, "Created", when, NULL);
            g_free (when);
            g_date_time_unref (created);
        }
        g_object_unref (info);
    }
    g_object_unref (file);
    gtk_widget_show_all (d);
    return d;
}

/* ---- the actions; data: a string (uri, path or folder) ---- */

static gboolean
open_file (gpointer data, GError **error)
{
    const gchar *uri = data;
    if (!open_uri (uri, error))
        return FALSE;
    gtk_recent_manager_add_item (gtk_recent_manager_get_default (), uri);
    return TRUE;
}

static gboolean
show_file (gpointer data, GError **error)
{
    const gchar *uris[] = { data, NULL };
    return show_in_folder (uris, error);
}

static gboolean
copy_path (gpointer data, GError **error)
{
    copy_text (data);
    return TRUE;
}

static gboolean
copy_file (gpointer data, GError **error)
{
    const gchar *uris[] = { data, NULL };
    copy_files (uris);
    return TRUE;
}

static gboolean
open_terminal (gpointer data, GError **error)
{
    const gchar *dir = data;
    if (have_program ("xfce4-terminal")) {
        gchar *option = g_strconcat ("--working-directory=", dir, NULL);
        const gchar *argv[] = { "xfce4-terminal", option, NULL };
        gboolean ok = spawn (argv, error);
        g_free (option);
        return ok;
    }
    const gchar *argv[] = { "x-terminal-emulator", NULL };
    return g_spawn_async (dir, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, error);
}

static gboolean
trash_file (gpointer data, GError **error)
{
    const gchar *path = data;
    GFile *file = g_file_new_for_path (path);
    gboolean ok = g_file_trash (file, NULL, error);
    g_object_unref (file);
    if (!ok)
        return FALSE;
    file_index_forget (file_index, path);
    return TRUE;
}

static Item *
make_item (FilesProvider *self, IndexedFile *f)
{
    const gchar *path = f->path;
    gchar *id = g_strconcat ("file:", path, NULL);
    Item *item = item_new (id, f->name);
    g_free (id);
    gchar *dirname = g_path_get_dirname (path);
    gchar *subtitle = tilde_path (dirname);
    item_set (&item->subtitle, subtitle);
    g_free (subtitle);
    item->customizable = FALSE;
    item->remember = FALSE;
    GIcon *icon = icon_for (f);
    item_set_icon (item, icon);
    g_object_unref (icon);
    item_set_detail (item, detail, indexed_file_ref (f), indexed_file_unref);
    GFile *file = g_file_new_for_path (path);
    gchar *uri = g_file_get_uri (file);
    g_object_unref (file);
    item_add (item, action_new ("Open", open_file, g_strdup (uri), g_free));
    item_add (item, action_new ("Show in Folder", show_file, g_strdup (uri), g_free));
    action_with_shortcut (item_add (item, action_new ("Copy Path", copy_path, g_strdup (path), g_free)),
                          GDK_KEY_c, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    action_with_shortcut (item_add (item, action_new (f->is_dir ? "Copy Folder" : "Copy File", copy_file,
                                                      g_strdup (uri), g_free)),
                          GDK_KEY_c, GDK_CONTROL_MASK | GDK_MOD1_MASK);
    if (have_program ("xfce4-terminal") || have_program ("x-terminal-emulator")) {
        gchar *dir = f->is_dir ? g_strdup (path) : g_strdup (dirname);
        action_with_shortcut (item_add (item, action_new ("Open Terminal Here", open_terminal, dir, g_free)),
                              GDK_KEY_t, GDK_CONTROL_MASK | GDK_SHIFT_MASK);
    }
    action_with_shortcut (action_confirmed (action_staying_open (
                              item_add (item, action_new ("Move to Trash", trash_file, g_strdup (path), g_free)))),
                          GDK_KEY_x, GDK_CONTROL_MASK);
    g_free (uri);
    g_free (dirname);
    return item;
}

static const ProviderClass files_class = {
    .search = files_search,
    .lookup = files_lookup,
    .scope_title = files_scope_title,
    .scope_placeholder = files_scope_placeholder,
    .search_scope = files_search_scope,
    .browse_scope = files_browse_scope,
    .detail_view = files_detail_view,
    .filters = files_filters,
    .set_filter = files_set_filter,
};

Provider *
files_provider_new (void)
{
    FilesProvider *self = g_new0 (FilesProvider, 1);
    self->parent.klass = &files_class;
    self->index = file_index_get_default ();
    self->index->provider = (Provider *) self;
    return (Provider *) self;
}
