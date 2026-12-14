/* The emoji grid, drawn by one widget. A FlowBox needs a widget per glyph,
 * and rebuilding ~2000 of them on each keystroke took up to a second; this
 * keeps a list of items and paints only the rows in view, so a new search
 * costs nothing but a redraw.
 *
 * Colours follow the theme's foreground, like the list rows: hover 4%,
 * selected 10%. */
namespace KoiLauncher {

class GlyphGrid : Gtk.DrawingArea {
    public const int CELL = 52;
    public const int PADDING = 8;
    private const int GLYPH_PX = 26;
    private const double RADIUS = 3;

    public signal void activated (Item item);
    public signal void selection_changed ();

    public int columns { get; private set; default = 1; }

    private GenericArray<Item> items = new GenericArray<Item> ();
    private int selected = -1;
    private int hovered = -1;
    private Pango.FontDescription font = new Pango.FontDescription ();

    public GlyphGrid () {
        add_events (Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.POINTER_MOTION_MASK
            | Gdk.EventMask.LEAVE_NOTIFY_MASK);
        has_tooltip = true;
        get_style_context ().add_class ("glyphs");
        font.set_absolute_size (GLYPH_PX * Pango.SCALE);
    }

    /* ---- contents ---- */

    public void set_items (GenericArray<Item> list) {
        items = list;
        selected = items.length > 0 ? 0 : -1;
        hovered = -1;
        queue_resize ();
        queue_draw ();
        selection_changed ();
    }

    public Item? selected_item () {
        return selected >= 0 && selected < items.length ? items[selected] : null;
    }

    public void move (int delta) {
        if (items.length == 0)
            return;
        selected = (selected + delta).clamp (0, items.length - 1);
        queue_draw ();
        selection_changed ();
    }

    /* Top of the selected cell's row, for scrolling it into view. */
    public int selected_y () {
        return selected < 0 ? 0 : PADDING + (selected / columns) * CELL;
    }

    /* ---- size: as tall as the rows the width allows ---- */

    private static int columns_for (int width) {
        return int.max (1, (width - 2 * PADDING) / CELL);
    }

    public override Gtk.SizeRequestMode get_request_mode () {
        return Gtk.SizeRequestMode.HEIGHT_FOR_WIDTH;
    }

    public override void get_preferred_width (out int minimum, out int natural) {
        minimum = natural = CELL + 2 * PADDING;
    }

    public override void get_preferred_height_for_width (int width, out int minimum, out int natural) {
        var cols = columns_for (width);
        var rows = (items.length + cols - 1) / cols;
        minimum = natural = rows * CELL + 2 * PADDING;
    }

    public override void get_preferred_height (out int minimum, out int natural) {
        get_preferred_height_for_width (CELL + 2 * PADDING, out minimum, out natural);
    }

    public override void size_allocate (Gtk.Allocation allocation) {
        base.size_allocate (allocation);
        columns = columns_for (allocation.width);
    }

    /* ---- drawing ---- */

    private int left () {
        return (get_allocated_width () - columns * CELL) / 2;
    }

    public override bool draw (Cairo.Context cr) {
        double x1, y1, x2, y2;
        cr.clip_extents (out x1, out y1, out x2, out y2);
        var first_row = int.max (0, ((int) y1 - PADDING) / CELL);
        var last_row = ((int) y2 - PADDING) / CELL;

        var style = get_style_context ();
        var fg = style.get_color (style.get_state ());
        var x0 = left ();

        for (int row = first_row; row <= last_row; row++) {
            for (int col = 0; col < columns; col++) {
                var i = row * columns + col;
                if (i >= items.length)
                    return false;
                var x = x0 + col * CELL;
                var y = PADDING + row * CELL;

                if (i == selected || i == hovered) {
                    cr.set_source_rgba (fg.red, fg.green, fg.blue, i == selected ? 0.10 : 0.04);
                    rounded (cr, x, y, CELL, CELL);
                    cr.fill ();
                }
                var layout = create_pango_layout (items[i].glyph ?? items[i].title);
                layout.set_font_description (font);
                int w, h;
                layout.get_pixel_size (out w, out h);
                cr.set_source_rgba (fg.red, fg.green, fg.blue, fg.alpha);
                cr.move_to (x + (CELL - w) / 2, y + (CELL - h) / 2);
                Pango.cairo_show_layout (cr, layout);
            }
        }
        return false;
    }

    private static void rounded (Cairo.Context cr, double x, double y, double w, double h) {
        cr.new_sub_path ();
        cr.arc (x + w - RADIUS, y + RADIUS, RADIUS, -Math.PI / 2, 0);
        cr.arc (x + w - RADIUS, y + h - RADIUS, RADIUS, 0, Math.PI / 2);
        cr.arc (x + RADIUS, y + h - RADIUS, RADIUS, Math.PI / 2, Math.PI);
        cr.arc (x + RADIUS, y + RADIUS, RADIUS, Math.PI, 3 * Math.PI / 2);
        cr.close_path ();
    }

    /* ---- pointer ---- */

    private int index_at (double x, double y) {
        var col = (int) Math.floor ((x - left ()) / CELL);
        var row = (int) Math.floor ((y - PADDING) / CELL);
        if (col < 0 || col >= columns || row < 0)
            return -1;
        var i = row * columns + col;
        return i < items.length ? i : -1;
    }

    public override bool button_press_event (Gdk.EventButton e) {
        var i = index_at (e.x, e.y);
        if (i < 0 || e.button != 1)
            return false;
        selected = i;
        queue_draw ();
        selection_changed ();
        activated (items[i]);
        return true;
    }

    public override bool motion_notify_event (Gdk.EventMotion e) {
        var i = index_at (e.x, e.y);
        if (i != hovered) {
            hovered = i;
            queue_draw ();
        }
        return false;
    }

    public override bool leave_notify_event (Gdk.EventCrossing e) {
        if (hovered != -1) {
            hovered = -1;
            queue_draw ();
        }
        return false;
    }

    public override bool query_tooltip (int x, int y, bool keyboard, Gtk.Tooltip tooltip) {
        var i = keyboard ? selected : index_at (x, y);
        if (i < 0)
            return false;
        tooltip.set_text (items[i].title);
        return true;
    }
}

}
