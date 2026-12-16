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

/* koi-launcher: shared declarations. */
#pragma once

#include <gtk/gtk.h>

/* ---- item.c: results, their actions, providers ---- */

/* Results are sorted by group first, then by score. */
typedef enum {
    GROUP_TOP,       /* calculator answers, links: the query *is* the result */
    GROUP_NORMAL,    /* apps, commands: ranked together under "Results" */
    GROUP_FALLBACK   /* web searches: always last */
} Group;

#define KL_ERROR (kl_error_quark ())
GQuark kl_error_quark (void);
enum { KL_ERROR_INVALID };

typedef struct _Provider Provider;
typedef struct _Form Form;

/* What an action does. Returns FALSE and sets error to show a message.
 * data belongs to the action (freed with its destroy notify). */
typedef gboolean (*ActionFunc) (gpointer data, GError **error);

/* One entry of the actions panel (Ctrl+K). The first action runs on
 * Enter, the second on Ctrl+Enter, others on their own shortcut.
 * Reference counted (action_ref / action_unref). */
typedef struct {
    gchar *title;
    /* Ask for a second Enter first (log out, shut down, ...). */
    gboolean confirm;
    /* Instead of running and hiding, the window: */
    Provider *opens;     /* searches only this provider (not a ref: providers live as long as the window) */
    gchar *complete;     /* puts this text in the search field; if it's already there, runs instead */
    Form *form;          /* shows this form (a ref) */
    /* Run, then stay open and refresh (delete, edit). */
    gboolean keep_open;
    guint key;
    GdkModifierType mods;
    ActionFunc func;     /* may be NULL: does nothing */
    gpointer data;
    GDestroyNotify destroy;
    /*< private >*/
    gint refs;
} Action;

/* func may be NULL. data is freed with destroy when the action goes. */
Action *action_new (const gchar *title, ActionFunc func, gpointer data, GDestroyNotify destroy);
Action *action_ref (Action *a);
void action_unref (Action *a);
/* These return a for chaining. */
Action *action_with_shortcut (Action *a, guint key, GdkModifierType mods);
Action *action_confirmed (Action *a);
Action *action_staying_open (Action *a);
Action *action_opening (const gchar *title, Provider *scope);
/* func: what Enter does once the text is in place and nothing more was typed. */
Action *action_completing (const gchar *title, const gchar *text, ActionFunc func, gpointer data,
                           GDestroyNotify destroy);
/* Takes a ref on form. */
Action *action_showing (const gchar *title, Form *form);
gboolean action_run (Action *a, GError **error);

/* Builds the preview pane for a selected item (clipboard, files, notes). */
typedef GtkWidget *(*DetailFunc) (gpointer data);

/* One result row. Reference counted (item_ref / item_unref). */
typedef struct {
    /* Stable id for history ("app:firefox-esr.desktop"). */
    gchar *id;
    gchar *title;
    gchar *subtitle;     /* or NULL */
    GIcon *icon;         /* a ref, or NULL */
    /* Dim text at the right edge ("Application", "Command"), or NULL. */
    gchar *accessory;
    /* Header when browsing (empty query), or for TOP/FALLBACK groups; "" for none. */
    gchar *section;
    Group group;
    /* Extra CSS class for the row ("calculator"), or NULL. */
    gchar *style;
    /* Text drawn instead of the icon (emoji, symbols), or NULL. */
    gchar *glyph;
    /* Offer "Set Alias…" and "Set Hotkey…" (needs lookup () to work). */
    gboolean customizable;
    /* Preview shown beside the list in scopes with detail_view (). */
    DetailFunc detail;
    gpointer detail_data;
    GDestroyNotify detail_destroy;
    double score;
    /* Count uses for ranking and the "Recent" section. */
    gboolean remember;
    GPtrArray *actions;  /* of Action, owned */
    /*< private >*/
    gint refs;
} Item;

/* customizable and remember start TRUE, group NORMAL, section "". */
Item *item_new (const gchar *id, const gchar *title);
Item *item_ref (Item *item);
void item_unref (Item *item);
/* Takes the action; returns it (not a new ref) for chaining. */
Action *item_add (Item *item, Action *action);
/* String fields: frees the old value, copies the new one (NULL allowed). */
void item_set (gchar **field, const gchar *value);
void item_set_icon (Item *item, GIcon *icon);           /* takes a new ref */
void item_set_icon_name (Item *item, const gchar *name);
void item_set_detail (Item *item, DetailFunc func, gpointer data, GDestroyNotify destroy);
/* A GPtrArray of Item that unrefs them. */
GPtrArray *items_new (void);

/* A source of results ("extension" in Raycast's terms). Every function
 * may be NULL, which gives the default noted next to it. Providers live
 * as long as the window. */
typedef struct {
    /* Add results matching a non-empty query (required). */
    void (*search) (Provider *p, const gchar *query, GPtrArray *results);
    /* Items shown with an empty query. Default: none. */
    void (*browse) (Provider *p, GPtrArray *results);
    /* Rebuild an item from its id (for "Recent", aliases and hotkeys), a
     * new ref, or NULL if not ours. Default: NULL. */
    Item *(*lookup) (Provider *p, const gchar *id);
    /* Called each time the window opens: reread files that may have changed. */
    void (*reload) (Provider *p);
    /* When opened as a scope (Action.opens). Defaults: "", "Search…". */
    const gchar *(*scope_title) (Provider *p);
    const gchar *(*scope_placeholder) (Provider *p);
    /* Search and browse while opened as a scope; default: search and browse. */
    void (*search_scope) (Provider *p, const gchar *query, GPtrArray *results);
    void (*browse_scope) (Provider *p, GPtrArray *results);
    /* Show a preview pane (Item.detail) beside the list. Default: FALSE. */
    gboolean (*detail_view) (Provider *p);
    /* A type filter in the search bar ("All Types", "Text Only", ...), a
     * NULL-terminated array owned by the provider; set_filter () gets the
     * chosen index. Default: none. */
    const gchar *const *(*filters) (Provider *p);
    void (*set_filter) (Provider *p, int index);
    /* Show results as a grid of glyphs instead of a list. Default: FALSE. */
    gboolean (*grid) (Provider *p);
    /* Ids this provider's recent items start with, for its own "Recent";
     * root search leaves them out. Default: NULL. */
    const gchar *(*history_prefix) (Provider *p);
} ProviderClass;

/* Every provider struct starts with this. */
struct _Provider {
    const ProviderClass *klass;
    /* Set by the window, for provider_changed (). */
    void (*changed) (Provider *p, gpointer data);
    gpointer changed_data;
};

void provider_search (Provider *p, const gchar *query, GPtrArray *results);
void provider_browse (Provider *p, GPtrArray *results);
Item *provider_lookup (Provider *p, const gchar *id);
void provider_reload (Provider *p);
const gchar *provider_scope_title (Provider *p);
const gchar *provider_scope_placeholder (Provider *p);
void provider_search_scope (Provider *p, const gchar *query, GPtrArray *results);
void provider_browse_scope (Provider *p, GPtrArray *results);
gboolean provider_detail_view (Provider *p);
const gchar *const *provider_filters (Provider *p);
void provider_set_filter (Provider *p, int index);
gboolean provider_grid (Provider *p);
const gchar *provider_history_prefix (Provider *p);
/* For results that come later (a folder walked in the background): the
 * window searches the provider again if it shows its results. */
void provider_changed (Provider *p);

/* ---- item.c, too: a small form shown in place of the results ---- */

typedef struct {
    gchar *key;
    gchar *label;
    gchar *value;
    gchar *placeholder;
    /* Records a key combination instead of text. */
    gboolean hotkey;
} FormField;

/* values: field key → text. Returns FALSE and sets error (a message to
 * show) when the values are refused. */
typedef gboolean (*FormSubmit) (GHashTable *values, gpointer data, GError **error);

/* Create Quicklink, Set Alias, Set Hotkey, a quicklink's argument.
 * Reference counted (form_ref / form_unref). */
struct _Form {
    gchar *title;
    gchar *submit_title;
    GPtrArray *fields;   /* of FormField, owned */
    /* Hide the launcher after submitting (opening a link); otherwise go
     * back to the results. */
    gboolean hide_after;
    FormSubmit func;
    gpointer data;
    GDestroyNotify destroy;
    /*< private >*/
    gint refs;
};

Form *form_new (const gchar *title, const gchar *submit_title, FormSubmit func, gpointer data,
                GDestroyNotify destroy);
Form *form_ref (Form *f);
void form_unref (Form *f);
/* value and placeholder may be NULL (""). Returns the field (owned by the form). */
FormField *form_add (Form *f, const gchar *key, const gchar *label, const gchar *value, const gchar *placeholder);
gboolean form_submit (Form *f, GHashTable *values, GError **error);

/* ---- config.c: aliases and hotkeys ---- */

void config_reload (void);
/* The ..._of / id_for_alias functions return a new string, or NULL for none. */
gchar *config_alias_of (const gchar *id);          /* new string or NULL */
gchar *config_id_for_alias (const gchar *alias);   /* new string or NULL */
gboolean config_set_alias (const gchar *id, const gchar *alias, GError **error);   /* "" removes */
gboolean config_hotkeys_supported (void);
gchar *config_hotkey_of (const gchar *id);         /* new string or NULL */
gboolean config_set_hotkey (const gchar *id, const gchar *accel, GError **error);  /* "" removes */
/* A new id for an item (a renamed quicklink) keeps its alias and hotkey. */
gboolean config_rename (const gchar *old_id, const gchar *new_id, GError **error);
gboolean config_forget (const gchar *id, GError **error);
gchar *config_label_of (const gchar *accel);       /* "Super+M" */

/* ---- history.c: what was used, how often and when ---- */

typedef struct _History History;
History *history_new (void);
void history_used (History *h, const gchar *id);
/* Forgets the ids exists () says are gone, then all but the most recently
 * used few hundred; saves if anything went. */
typedef gboolean (*HistoryExists) (const gchar *id, gpointer data);
void history_prune (History *h, HistoryExists exists, gpointer data);
/* 0..1: grows with use, halves after about two weeks without. */
double history_boost (History *h, const gchar *id);
/* The n ids with the highest boost; only those starting with only (or
 * NULL), and none starting with skip (or NULL). NULL-terminated, free
 * with g_strfreev. */
gchar **history_recent (History *h, int n, const gchar *only, const gchar *skip);

/* ---- fuzzy.c: match scores in [0, 1]; 0 means no match ---- */

double fuzzy_score (const gchar *query, const gchar *text);
/* For many texts at once: query and text already g_utf8_casefold ()ed. */
double fuzzy_score_folded (const gchar *q, const gchar *t);

/* ---- util.c ---- */

GAppLaunchContext *launch_context (void);   /* new ref */
/* Start a program without waiting for it (argv NULL-terminated). */
gboolean spawn (const gchar *const *argv, GError **error);
gboolean open_uri (const gchar *uri, GError **error);
/* Must run before the window hides: on Wayland only a focused window may
 * set the clipboard. */
void copy_text (const gchar *text);
/* Files for pasting into a file manager, a terminal or an editor. */
void copy_files (const gchar *const *uris);
/* Pasting means faking Ctrl+V in the app below: X11 with xdotool. */
gboolean can_paste (void);
/* Press Ctrl+V once the window has hidden (after filling the clipboard). */
void paste_soon (void);
/* The end of text's first max_chars characters (or of text): for cutting
 * long text in any script without reading past its end. */
const gchar *utf8_cut (const gchar *text, glong max_chars);
/* Make a string read from a file valid UTF-8 (U+FFFD for bad bytes). */
void make_valid_utf8 (gchar **text);
gchar *tilde_path (const gchar *path);            /* ~/Documents/a.txt */
gchar *friendly_time (gint64 seconds);            /* "Today at 14:05" */
/* Calendar days from a's date to b's: right across daylight saving changes. */
int calendar_days_between (GDateTime *a, GDateTime *b);
int day_difference (GDateTime *then);             /* calendar days before today */
const gchar *date_section (gint64 seconds);       /* "Today", "This Week", ... */
gboolean have_program (const gchar *name);
/* Open the folders holding these files, with the files selected. */
gboolean show_in_folder (const gchar *const *uris, GError **error);

/* ---- detail.c: the preview pane ---- */

/* box.detail: preview on top, then an "Information" table. */
GtkWidget *detail_view_new (void);
void detail_view_set_preview (GtkWidget *view, GtkWidget *widget);
/* Wrapped text; returns the label. */
GtkWidget *detail_view_set_text (GtkWidget *view, const gchar *text, gboolean monospace);
void detail_view_set_image (GtkWidget *view, GdkPixbuf *pixbuf);
void detail_view_set_icon (GtkWidget *view, GIcon *icon);
/* Skipped when value is NULL or empty. icon may be NULL. */
void detail_view_add_row (GtkWidget *view, const gchar *key, const gchar *value, GIcon *icon);
/* A square of colour with a light border (new ref). */
GdkPixbuf *swatch (const GdkRGBA *color, int size, int radius);
void rounded (cairo_t *cr, double x, double y, double w, double h, double r);
gchar *human_size (gint64 bytes);

/* ---- style.c ---- */

void style_init (void);

/* ---- glyph-grid.c: emoji and symbols as one drawn grid ---- */

#define GLYPH_GRID_CELL 52
#define GLYPH_GRID_PADDING 8
/* Signals: "activated" (gpointer: Item*), "selection-changed". */
GtkWidget *glyph_grid_new (void);
void glyph_grid_set_items (GtkWidget *grid, GPtrArray *items);
Item *glyph_grid_selected_item (GtkWidget *grid);   /* not a new ref, or NULL */
void glyph_grid_move (GtkWidget *grid, int delta);
int glyph_grid_selected_y (GtkWidget *grid);
int glyph_grid_columns (GtkWidget *grid);

/* ---- providers/ ---- */

Provider *calculator_provider_new (void);
Provider *shell_provider_new (void);
Provider *web_provider_new (void);
Provider *system_provider_new (void);
Provider *emoji_provider_new (History *history);
Provider *quicklinks_provider_new (void);
Provider *clipboard_provider_new (void);
Provider *files_provider_new (void);
Provider *notes_provider_new (GtkApplication *app);
/* A note's title: its first non-empty line, without "#"s. A new string. */
gchar *note_title_of (const gchar *text);
/* The preview of a text file: its first 60 lines. A new string. */
gchar *file_text_head (GFile *file);
Provider *apps_provider_new (void);

/* units.c, dates.c, calculator.c: used by the calculator provider. */
gboolean units_convert (const gchar *query, double *value, gchar **text);
gchar *units_format (double value);
gboolean calc_evaluate (const gchar *text, double *value, gboolean need_operator);
gchar *calc_format (double v);
/* A date answer; NULL if the query isn't one. */
typedef struct {
    gchar *title;
    gchar *subtitle;
    /* For "Copy ISO": "" if the answer isn't a date. */
    gchar *iso;
} DateAnswer;
DateAnswer *dates_evaluate (const gchar *query);
void date_answer_free (DateAnswer *a);

/* ---- window.c: the launcher window ---- */

GtkWidget *launcher_window_new (GtkApplication *app);
void launcher_window_toggle (GtkWidget *window);
void launcher_window_run_id (GtkWidget *window, const gchar *id);
