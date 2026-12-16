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

/* The preview pane beside the list in clipboard, file and note scopes:
 * the content on top, then an "Information" table, like Raycast's.
 *
 *   box.detail
 *     box.detail-preview: (whatever the provider shows)
 *     separator
 *     label.section ("Information")
 *     grid.detail-info: label.info-key, box.info-value (image, label) */
#include <string.h>
#include "koi-launcher.h"

static void
add_class (GtkWidget *widget, const gchar *name)
{
    gtk_style_context_add_class (gtk_widget_get_style_context (widget), name);
}

GtkWidget *
detail_view_new (void)
{
    GtkWidget *view = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (view, "detail");
    GtkWidget *preview_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    add_class (preview_box, "detail-preview");
    GtkWidget *scroller = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand (scroller, TRUE);
    gtk_container_add (GTK_CONTAINER (scroller), preview_box);
    gtk_box_pack_start (GTK_BOX (view), scroller, TRUE, TRUE, 0);
    gtk_box_pack_start (GTK_BOX (view), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);
    GtkWidget *header = gtk_label_new ("Information");
    gtk_label_set_xalign (GTK_LABEL (header), 0);
    add_class (header, "section");
    gtk_box_pack_start (GTK_BOX (view), header, FALSE, FALSE, 0);
    GtkWidget *info = gtk_grid_new ();
    gtk_grid_set_column_spacing (GTK_GRID (info), 0);
    add_class (info, "detail-info");
    gtk_box_pack_start (GTK_BOX (view), info, FALSE, FALSE, 0);
    g_object_set_data (G_OBJECT (view), "preview-box", preview_box);
    g_object_set_data (G_OBJECT (view), "info", info);
    return view;
}

void
detail_view_set_preview (GtkWidget *view, GtkWidget *widget)
{
    GtkWidget *preview_box = g_object_get_data (G_OBJECT (view), "preview-box");
    gtk_box_pack_start (GTK_BOX (preview_box), widget, TRUE, TRUE, 0);
}

/* Wrapped text, as in a text editor's read-only view. */
GtkWidget *
detail_view_set_text (GtkWidget *view, const gchar *text, gboolean monospace)
{
    /* Megabytes of text would take a while to lay out. */
    gchar *shown;
    if (strlen (text) > 20000) {
        const gchar *cut = g_utf8_offset_to_pointer (text, 5000);
        gchar *head = g_strndup (text, cut - text);
        shown = g_strconcat (head, "…", NULL);
        g_free (head);
    } else {
        shown = g_strdup (text);
    }
    GtkWidget *label = gtk_label_new (shown);
    g_free (shown);
    gtk_label_set_xalign (GTK_LABEL (label), 0);
    gtk_label_set_yalign (GTK_LABEL (label), 0);
    gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
    gtk_label_set_line_wrap_mode (GTK_LABEL (label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars (GTK_LABEL (label), 1);   /* wrap at the pane's width */
    gtk_widget_set_hexpand (label, TRUE);
    add_class (label, "detail-text");
    if (monospace)
        add_class (label, "monospace");
    detail_view_set_preview (view, label);
    return label;
}

/* A picture scaled to fit the pane. */
void
detail_view_set_image (GtkWidget *view, GdkPixbuf *pixbuf)
{
    double max_w = 330.0, max_h = 220.0;
    int w = gdk_pixbuf_get_width (pixbuf), h = gdk_pixbuf_get_height (pixbuf);
    double scale = MIN (1.0, MIN (max_w / w, max_h / h));
    GdkPixbuf *scaled = scale < 1.0
        ? gdk_pixbuf_scale_simple (pixbuf, (int) (w * scale), (int) (h * scale), GDK_INTERP_BILINEAR)
        : g_object_ref (pixbuf);
    GtkWidget *image = gtk_image_new_from_pixbuf (scaled);
    g_object_unref (scaled);
    gtk_widget_set_valign (image, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand (image, TRUE);
    add_class (image, "detail-image");
    detail_view_set_preview (view, image);
}

/* A big themed icon, for things without a picture. */
void
detail_view_set_icon (GtkWidget *view, GIcon *icon)
{
    GtkWidget *image = gtk_image_new_from_gicon (icon, GTK_ICON_SIZE_DIALOG);
    gtk_image_set_pixel_size (GTK_IMAGE (image), 96);
    gtk_widget_set_valign (image, GTK_ALIGN_CENTER);
    gtk_widget_set_vexpand (image, TRUE);
    detail_view_set_preview (view, image);
}

void
detail_view_add_row (GtkWidget *view, const gchar *key, const gchar *value, GIcon *icon)
{
    if (value == NULL || *value == '\0')
        return;
    GtkWidget *info = g_object_get_data (G_OBJECT (view), "info");
    int rows = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (view), "rows"));
    GtkWidget *k = gtk_label_new (key);
    gtk_label_set_xalign (GTK_LABEL (k), 0);
    gtk_widget_set_valign (k, GTK_ALIGN_START);
    add_class (k, "info-key");
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign (box, GTK_ALIGN_END);
    gtk_widget_set_hexpand (box, TRUE);
    add_class (box, "info-value");
    if (icon != NULL) {
        GtkWidget *image = gtk_image_new_from_gicon (icon, GTK_ICON_SIZE_MENU);
        gtk_image_set_pixel_size (GTK_IMAGE (image), 16);
        gtk_box_pack_start (GTK_BOX (box), image, FALSE, FALSE, 0);
    }
    GtkWidget *v = gtk_label_new (value);
    gtk_label_set_xalign (GTK_LABEL (v), 1);
    gtk_label_set_ellipsize (GTK_LABEL (v), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars (GTK_LABEL (v), 34);
    gtk_label_set_selectable (GTK_LABEL (v), FALSE);
    gtk_box_pack_start (GTK_BOX (box), v, FALSE, FALSE, 0);
    gtk_grid_attach (GTK_GRID (info), k, 0, rows, 1, 1);
    gtk_grid_attach (GTK_GRID (info), box, 1, rows, 1, 1);
    g_object_set_data (G_OBJECT (view), "rows", GINT_TO_POINTER (rows + 1));
}

static void
rounded (cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path (cr);
    cairo_arc (cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc (cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc (cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc (cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path (cr);
}

/* A square of colour (with a light border so white shows), for list rows. */
GdkPixbuf *
swatch (const GdkRGBA *color, int size, int radius)
{
    cairo_surface_t *surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create (surface);
    rounded (cr, 0.5, 0.5, size - 1, size - 1, radius);
    gdk_cairo_set_source_rgba (cr, color);
    cairo_fill_preserve (cr);
    cairo_set_source_rgba (cr, 0.5, 0.5, 0.5, 0.35);
    cairo_set_line_width (cr, 1);
    cairo_stroke (cr);
    cairo_destroy (cr);
    GdkPixbuf *pixbuf = gdk_pixbuf_get_from_surface (surface, 0, 0, size, size);
    cairo_surface_destroy (surface);
    return pixbuf;
}

/* 1.2 MB */
gchar *
human_size (gint64 bytes)
{
    return g_format_size ((guint64) bytes);
}
