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

/* The emoji grid, drawn by one widget. A FlowBox needs a widget per glyph,
 * and rebuilding ~2000 of them on each keystroke took up to a second; this
 * keeps a list of items and paints only the rows in view, so a new search
 * costs nothing but a redraw.
 *
 * Colours follow the theme's foreground, like the list rows: hover 4%,
 * selected 10%. */
#include <math.h>
#include "koi-launcher.h"

#define CELL GLYPH_GRID_CELL
#define PADDING GLYPH_GRID_PADDING
#define GLYPH_PX 26
#define RADIUS 3.0

typedef struct {
    GtkDrawingArea parent;
    int columns;
    GPtrArray *items;   /* of Item */
    int selected;
    int hovered;
    PangoFontDescription *font;
} GlyphGrid;

typedef struct {
    GtkDrawingAreaClass parent;
} GlyphGridClass;

static GType glyph_grid_get_type (void);
G_DEFINE_TYPE (GlyphGrid, glyph_grid, GTK_TYPE_DRAWING_AREA)
#define GLYPH_GRID(o) ((GlyphGrid *) (o))

enum { ACTIVATED, SELECTION_CHANGED, N_SIGNALS };
static guint signals[N_SIGNALS];

/* ---- contents ---- */

void
glyph_grid_set_items (GtkWidget *widget, GPtrArray *list)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    g_ptr_array_unref (g->items);
    g->items = g_ptr_array_ref (list);
    g->selected = g->items->len > 0 ? 0 : -1;
    g->hovered = -1;
    gtk_widget_queue_resize (widget);
    gtk_widget_queue_draw (widget);
    g_signal_emit (g, signals[SELECTION_CHANGED], 0);
}

Item *
glyph_grid_selected_item (GtkWidget *widget)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    return g->selected >= 0 && g->selected < (int) g->items->len ? g_ptr_array_index (g->items, g->selected) : NULL;
}

void
glyph_grid_move (GtkWidget *widget, int delta)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    if (g->items->len == 0)
        return;
    g->selected = CLAMP (g->selected + delta, 0, (int) g->items->len - 1);
    gtk_widget_queue_draw (widget);
    g_signal_emit (g, signals[SELECTION_CHANGED], 0);
}

/* Top of the selected cell's row, for scrolling it into view. */
int
glyph_grid_selected_y (GtkWidget *widget)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    return g->selected < 0 ? 0 : PADDING + (g->selected / g->columns) * CELL;
}

int
glyph_grid_columns (GtkWidget *widget)
{
    return GLYPH_GRID (widget)->columns;
}

/* ---- size: as tall as the rows the width allows ---- */

static int
columns_for (int width)
{
    return MAX (1, (width - 2 * PADDING) / CELL);
}

static GtkSizeRequestMode
get_request_mode (GtkWidget *widget)
{
    return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH;
}

static void
get_preferred_width (GtkWidget *widget, int *minimum, int *natural)
{
    *minimum = *natural = CELL + 2 * PADDING;
}

static void
get_preferred_height_for_width (GtkWidget *widget, int width, int *minimum, int *natural)
{
    int cols = columns_for (width);
    int rows = ((int) GLYPH_GRID (widget)->items->len + cols - 1) / cols;
    *minimum = *natural = rows * CELL + 2 * PADDING;
}

static void
get_preferred_height (GtkWidget *widget, int *minimum, int *natural)
{
    get_preferred_height_for_width (widget, CELL + 2 * PADDING, minimum, natural);
}

static void
size_allocate (GtkWidget *widget, GtkAllocation *allocation)
{
    GTK_WIDGET_CLASS (glyph_grid_parent_class)->size_allocate (widget, allocation);
    GLYPH_GRID (widget)->columns = columns_for (allocation->width);
}

/* ---- drawing ---- */

static int
left (GlyphGrid *g)
{
    return (gtk_widget_get_allocated_width (GTK_WIDGET (g)) - g->columns * CELL) / 2;
}

static void
cell_path (cairo_t *cr, double x, double y, double w, double h)
{
    cairo_new_sub_path (cr);
    cairo_arc (cr, x + w - RADIUS, y + RADIUS, RADIUS, -G_PI / 2, 0);
    cairo_arc (cr, x + w - RADIUS, y + h - RADIUS, RADIUS, 0, G_PI / 2);
    cairo_arc (cr, x + RADIUS, y + h - RADIUS, RADIUS, G_PI / 2, G_PI);
    cairo_arc (cr, x + RADIUS, y + RADIUS, RADIUS, G_PI, 3 * G_PI / 2);
    cairo_close_path (cr);
}

static gboolean
draw (GtkWidget *widget, cairo_t *cr)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    double x1, y1, x2, y2;
    cairo_clip_extents (cr, &x1, &y1, &x2, &y2);
    int first_row = MAX (0, ((int) y1 - PADDING) / CELL);
    int last_row = ((int) y2 - PADDING) / CELL;

    GtkStyleContext *style = gtk_widget_get_style_context (widget);
    GdkRGBA fg;
    gtk_style_context_get_color (style, gtk_style_context_get_state (style), &fg);
    int x0 = left (g);

    for (int row = first_row; row <= last_row; row++) {
        for (int col = 0; col < g->columns; col++) {
            int i = row * g->columns + col;
            if (i >= (int) g->items->len)
                return FALSE;
            Item *item = g_ptr_array_index (g->items, i);
            int x = x0 + col * CELL;
            int y = PADDING + row * CELL;

            if (i == g->selected || i == g->hovered) {
                cairo_set_source_rgba (cr, fg.red, fg.green, fg.blue, i == g->selected ? 0.10 : 0.04);
                cell_path (cr, x, y, CELL, CELL);
                cairo_fill (cr);
            }
            PangoLayout *layout = gtk_widget_create_pango_layout (widget,
                                                                  item->glyph != NULL ? item->glyph : item->title);
            pango_layout_set_font_description (layout, g->font);
            int w, h;
            pango_layout_get_pixel_size (layout, &w, &h);
            cairo_set_source_rgba (cr, fg.red, fg.green, fg.blue, fg.alpha);
            cairo_move_to (cr, x + (CELL - w) / 2, y + (CELL - h) / 2);
            pango_cairo_show_layout (cr, layout);
            g_object_unref (layout);
        }
    }
    return FALSE;
}

/* ---- pointer ---- */

static int
index_at (GlyphGrid *g, double x, double y)
{
    int col = (int) floor ((x - left (g)) / CELL);
    int row = (int) floor ((y - PADDING) / CELL);
    if (col < 0 || col >= g->columns || row < 0)
        return -1;
    int i = row * g->columns + col;
    return i < (int) g->items->len ? i : -1;
}

static gboolean
button_press_event (GtkWidget *widget, GdkEventButton *e)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    int i = index_at (g, e->x, e->y);
    if (i < 0 || e->button != 1)
        return FALSE;
    g->selected = i;
    gtk_widget_queue_draw (widget);
    g_signal_emit (g, signals[SELECTION_CHANGED], 0);
    g_signal_emit (g, signals[ACTIVATED], 0, g_ptr_array_index (g->items, i));
    return TRUE;
}

static gboolean
motion_notify_event (GtkWidget *widget, GdkEventMotion *e)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    int i = index_at (g, e->x, e->y);
    if (i != g->hovered) {
        g->hovered = i;
        gtk_widget_queue_draw (widget);
    }
    return FALSE;
}

static gboolean
leave_notify_event (GtkWidget *widget, GdkEventCrossing *e)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    if (g->hovered != -1) {
        g->hovered = -1;
        gtk_widget_queue_draw (widget);
    }
    return FALSE;
}

static gboolean
query_tooltip (GtkWidget *widget, int x, int y, gboolean keyboard, GtkTooltip *tooltip)
{
    GlyphGrid *g = GLYPH_GRID (widget);
    int i = keyboard ? g->selected : index_at (g, x, y);
    if (i < 0 || i >= (int) g->items->len)
        return FALSE;
    gtk_tooltip_set_text (tooltip, ((Item *) g_ptr_array_index (g->items, i))->title);
    return TRUE;
}

/* ---- type ---- */

static void
glyph_grid_finalize (GObject *object)
{
    GlyphGrid *g = GLYPH_GRID (object);
    g_ptr_array_unref (g->items);
    pango_font_description_free (g->font);
    G_OBJECT_CLASS (glyph_grid_parent_class)->finalize (object);
}

static void
glyph_grid_class_init (GlyphGridClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);
    object_class->finalize = glyph_grid_finalize;
    widget_class->get_request_mode = get_request_mode;
    widget_class->get_preferred_width = get_preferred_width;
    widget_class->get_preferred_height_for_width = get_preferred_height_for_width;
    widget_class->get_preferred_height = get_preferred_height;
    widget_class->size_allocate = size_allocate;
    widget_class->draw = draw;
    widget_class->button_press_event = button_press_event;
    widget_class->motion_notify_event = motion_notify_event;
    widget_class->leave_notify_event = leave_notify_event;
    widget_class->query_tooltip = query_tooltip;
    signals[ACTIVATED] = g_signal_new ("activated", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0,
                                       NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_POINTER);
    signals[SELECTION_CHANGED] = g_signal_new ("selection-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                               0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
glyph_grid_init (GlyphGrid *g)
{
    g->columns = 1;
    g->items = items_new ();
    g->selected = -1;
    g->hovered = -1;
    g->font = pango_font_description_new ();
    pango_font_description_set_absolute_size (g->font, GLYPH_PX * PANGO_SCALE);
    gtk_widget_add_events (GTK_WIDGET (g), GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
    gtk_widget_set_has_tooltip (GTK_WIDGET (g), TRUE);
    gtk_style_context_add_class (gtk_widget_get_style_context (GTK_WIDGET (g)), "glyphs");
}

GtkWidget *
glyph_grid_new (void)
{
    return g_object_new (glyph_grid_get_type (), NULL);
}
