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

/* What providers return: one result row and the things it can do; the
 * provider defaults; and the small forms shown in place of the results
 * (Create Quicklink, Set Alias, Set Hotkey, a quicklink's argument). */
#include "koi-launcher.h"

G_DEFINE_QUARK (koi-launcher-error-quark, kl_error)

/* ---- actions ---- */

Action *
action_new (const gchar *title, ActionFunc func, gpointer data, GDestroyNotify destroy)
{
    Action *a = g_new0 (Action, 1);
    a->refs = 1;
    a->title = g_strdup (title);
    a->func = func;
    a->data = data;
    a->destroy = destroy;
    return a;
}

Action *
action_ref (Action *a)
{
    g_atomic_int_inc (&a->refs);
    return a;
}

void
action_unref (Action *a)
{
    if (a == NULL || !g_atomic_int_dec_and_test (&a->refs))
        return;
    if (a->destroy != NULL)
        a->destroy (a->data);
    if (a->form != NULL)
        form_unref (a->form);
    g_free (a->title);
    g_free (a->complete);
    g_free (a);
}

Action *
action_with_shortcut (Action *a, guint key, GdkModifierType mods)
{
    a->key = key;
    a->mods = mods;
    return a;
}

Action *
action_confirmed (Action *a)
{
    a->confirm = TRUE;
    return a;
}

Action *
action_staying_open (Action *a)
{
    a->keep_open = TRUE;
    return a;
}

Action *
action_opening (const gchar *title, Provider *scope)
{
    Action *a = action_new (title, NULL, NULL, NULL);
    a->opens = scope;
    return a;
}

Action *
action_completing (const gchar *title, const gchar *text, ActionFunc func, gpointer data, GDestroyNotify destroy)
{
    Action *a = action_new (title, func, data, destroy);
    a->complete = g_strdup (text);
    return a;
}

Action *
action_showing (const gchar *title, Form *form)
{
    Action *a = action_new (title, NULL, NULL, NULL);
    a->form = form_ref (form);
    return a;
}

gboolean
action_run (Action *a, GError **error)
{
    return a->func == NULL || a->func (a->data, error);
}

/* ---- items ---- */

Item *
item_new (const gchar *id, const gchar *title)
{
    Item *item = g_new0 (Item, 1);
    item->refs = 1;
    item->id = g_strdup (id);
    item->title = g_strdup (title);
    item->section = g_strdup ("");
    item->group = GROUP_NORMAL;
    item->customizable = TRUE;
    item->remember = TRUE;
    item->actions = g_ptr_array_new_with_free_func ((GDestroyNotify) action_unref);
    return item;
}

Item *
item_ref (Item *item)
{
    g_atomic_int_inc (&item->refs);
    return item;
}

void
item_unref (Item *item)
{
    if (item == NULL || !g_atomic_int_dec_and_test (&item->refs))
        return;
    g_free (item->id);
    g_free (item->title);
    g_free (item->subtitle);
    g_clear_object (&item->icon);
    g_free (item->accessory);
    g_free (item->section);
    g_free (item->style);
    g_free (item->glyph);
    if (item->detail_destroy != NULL)
        item->detail_destroy (item->detail_data);
    g_ptr_array_unref (item->actions);
    g_free (item);
}

Action *
item_add (Item *item, Action *action)
{
    g_ptr_array_add (item->actions, action);
    return action;
}

void
item_set (gchar **field, const gchar *value)
{
    gchar *old = *field;
    *field = g_strdup (value);
    g_free (old);
}

void
item_set_icon (Item *item, GIcon *icon)
{
    GIcon *old = item->icon;
    item->icon = icon != NULL ? g_object_ref (icon) : NULL;
    g_clear_object (&old);
}

void
item_set_icon_name (Item *item, const gchar *name)
{
    GIcon *icon = g_themed_icon_new (name);
    item_set_icon (item, icon);
    g_object_unref (icon);
}

void
item_set_detail (Item *item, DetailFunc func, gpointer data, GDestroyNotify destroy)
{
    if (item->detail_destroy != NULL)
        item->detail_destroy (item->detail_data);
    item->detail = func;
    item->detail_data = data;
    item->detail_destroy = destroy;
}

GPtrArray *
items_new (void)
{
    return g_ptr_array_new_with_free_func ((GDestroyNotify) item_unref);
}

/* ---- providers: the defaults ---- */

void
provider_search (Provider *p, const gchar *query, GPtrArray *results)
{
    p->klass->search (p, query, results);
}

void
provider_browse (Provider *p, GPtrArray *results)
{
    if (p->klass->browse != NULL)
        p->klass->browse (p, results);
}

Item *
provider_lookup (Provider *p, const gchar *id)
{
    return p->klass->lookup != NULL ? p->klass->lookup (p, id) : NULL;
}

void
provider_reload (Provider *p)
{
    if (p->klass->reload != NULL)
        p->klass->reload (p);
}

const gchar *
provider_scope_title (Provider *p)
{
    return p->klass->scope_title != NULL ? p->klass->scope_title (p) : "";
}

const gchar *
provider_scope_placeholder (Provider *p)
{
    return p->klass->scope_placeholder != NULL ? p->klass->scope_placeholder (p) : "Search…";
}

void
provider_search_scope (Provider *p, const gchar *query, GPtrArray *results)
{
    if (p->klass->search_scope != NULL)
        p->klass->search_scope (p, query, results);
    else
        provider_search (p, query, results);
}

void
provider_browse_scope (Provider *p, GPtrArray *results)
{
    if (p->klass->browse_scope != NULL)
        p->klass->browse_scope (p, results);
    else
        provider_browse (p, results);
}

gboolean
provider_detail_view (Provider *p)
{
    return p->klass->detail_view != NULL && p->klass->detail_view (p);
}

const gchar *const *
provider_filters (Provider *p)
{
    static const gchar *const none[] = { NULL };
    const gchar *const *filters = p->klass->filters != NULL ? p->klass->filters (p) : NULL;
    return filters != NULL ? filters : none;
}

void
provider_set_filter (Provider *p, int index)
{
    if (p->klass->set_filter != NULL)
        p->klass->set_filter (p, index);
}

gboolean
provider_grid (Provider *p)
{
    return p->klass->grid != NULL && p->klass->grid (p);
}

const gchar *
provider_history_prefix (Provider *p)
{
    return p->klass->history_prefix != NULL ? p->klass->history_prefix (p) : NULL;
}

void
provider_changed (Provider *p)
{
    if (p->changed != NULL)
        p->changed (p, p->changed_data);
}

/* ---- forms ---- */

static void
field_free (FormField *f)
{
    g_free (f->key);
    g_free (f->label);
    g_free (f->value);
    g_free (f->placeholder);
    g_free (f);
}

Form *
form_new (const gchar *title, const gchar *submit_title, FormSubmit func, gpointer data, GDestroyNotify destroy)
{
    Form *f = g_new0 (Form, 1);
    f->refs = 1;
    f->title = g_strdup (title);
    f->submit_title = g_strdup (submit_title);
    f->fields = g_ptr_array_new_with_free_func ((GDestroyNotify) field_free);
    f->func = func;
    f->data = data;
    f->destroy = destroy;
    return f;
}

Form *
form_ref (Form *f)
{
    g_atomic_int_inc (&f->refs);
    return f;
}

void
form_unref (Form *f)
{
    if (f == NULL || !g_atomic_int_dec_and_test (&f->refs))
        return;
    if (f->destroy != NULL)
        f->destroy (f->data);
    g_free (f->title);
    g_free (f->submit_title);
    g_ptr_array_unref (f->fields);
    g_free (f);
}

FormField *
form_add (Form *f, const gchar *key, const gchar *label, const gchar *value, const gchar *placeholder)
{
    FormField *field = g_new0 (FormField, 1);
    field->key = g_strdup (key);
    field->label = g_strdup (label);
    field->value = g_strdup (value != NULL ? value : "");
    field->placeholder = g_strdup (placeholder != NULL ? placeholder : "");
    g_ptr_array_add (f->fields, field);
    return field;
}

gboolean
form_submit (Form *f, GHashTable *values, GError **error)
{
    return f->func (values, f->data, error);
}
