/* The preview pane beside the list in clipboard, file and note scopes:
 * the content on top, then an "Information" table, like Raycast's.
 *
 *   box.detail
 *     box.detail-preview: (whatever the provider shows)
 *     separator
 *     label.section ("Information")
 *     grid.detail-info: label.info-key, box.info-value (image, label)
 */
namespace KoiLauncher {

public class DetailView : Gtk.Box {
    private Gtk.Box preview_box;
    private Gtk.Grid info;
    private int rows;

    public DetailView () {
        Object (orientation: Gtk.Orientation.VERTICAL, spacing: 0);
        get_style_context ().add_class ("detail");
        preview_box = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        preview_box.get_style_context ().add_class ("detail-preview");
        var scroller = new Gtk.ScrolledWindow (null, null);
        scroller.hscrollbar_policy = Gtk.PolicyType.NEVER;
        scroller.vexpand = true;
        scroller.add (preview_box);
        pack_start (scroller, true, true, 0);
        pack_start (new Gtk.Separator (Gtk.Orientation.HORIZONTAL), false, false, 0);
        var header = new Gtk.Label ("Information");
        header.xalign = 0;
        header.get_style_context ().add_class ("section");
        pack_start (header, false, false, 0);
        info = new Gtk.Grid ();
        info.column_spacing = 0;
        info.get_style_context ().add_class ("detail-info");
        pack_start (info, false, false, 0);
    }

    public void set_preview (Gtk.Widget widget) {
        preview_box.pack_start (widget, true, true, 0);
    }

    /* Wrapped text, as in a text editor's read-only view. */
    public Gtk.Label set_text (string text, bool monospace = true) {
        /* Megabytes of text would take a while to lay out. */
        var shown = text.length > 20000 ? text.substring (0, text.index_of_nth_char (5000)) + "…" : text;
        var label = new Gtk.Label (shown);
        label.xalign = 0;
        label.yalign = 0;
        label.wrap = true;
        label.wrap_mode = Pango.WrapMode.WORD_CHAR;
        label.max_width_chars = 1;   /* wrap at the pane's width */
        label.hexpand = true;
        label.get_style_context ().add_class ("detail-text");
        if (monospace)
            label.get_style_context ().add_class ("monospace");
        set_preview (label);
        return label;
    }

    /* A picture scaled to fit the pane. */
    public void set_image (Gdk.Pixbuf pixbuf) {
        var max_w = 330.0, max_h = 220.0;
        var scale = double.min (1.0, double.min (max_w / pixbuf.width, max_h / pixbuf.height));
        var scaled = scale < 1.0
            ? pixbuf.scale_simple ((int) (pixbuf.width * scale), (int) (pixbuf.height * scale), Gdk.InterpType.BILINEAR)
            : pixbuf;
        var image = new Gtk.Image.from_pixbuf (scaled);
        image.valign = Gtk.Align.CENTER;
        image.vexpand = true;
        image.get_style_context ().add_class ("detail-image");
        set_preview (image);
    }

    /* A big themed icon, for things without a picture. */
    public void set_icon (Icon icon) {
        var image = new Gtk.Image.from_gicon (icon, Gtk.IconSize.DIALOG);
        image.pixel_size = 96;
        image.valign = Gtk.Align.CENTER;
        image.vexpand = true;
        set_preview (image);
    }

    public void add_row (string key, string? value, Icon? icon = null) {
        if (value == null || value == "")
            return;
        var k = new Gtk.Label (key);
        k.xalign = 0;
        k.valign = Gtk.Align.START;
        k.get_style_context ().add_class ("info-key");
        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 6);
        box.halign = Gtk.Align.END;
        box.hexpand = true;
        box.get_style_context ().add_class ("info-value");
        if (icon != null) {
            var image = new Gtk.Image.from_gicon (icon, Gtk.IconSize.MENU);
            image.pixel_size = 16;
            box.pack_start (image, false, false, 0);
        }
        var v = new Gtk.Label (value);
        v.xalign = 1;
        v.ellipsize = Pango.EllipsizeMode.MIDDLE;
        v.max_width_chars = 34;
        v.selectable = false;
        box.pack_start (v, false, false, 0);
        info.attach (k, 0, rows);
        info.attach (box, 1, rows);
        rows++;
    }
}

/* A square of colour (with a light border so white shows), as a GIcon
 * for list rows. */
public Gdk.Pixbuf swatch (Gdk.RGBA color, int size, int radius = 3) {
    var surface = new Cairo.ImageSurface (Cairo.Format.ARGB32, size, size);
    var cr = new Cairo.Context (surface);
    rounded (cr, 0.5, 0.5, size - 1, size - 1, radius);
    Gdk.cairo_set_source_rgba (cr, color);
    cr.fill_preserve ();
    cr.set_source_rgba (0.5, 0.5, 0.5, 0.35);
    cr.set_line_width (1);
    cr.stroke ();
    return Gdk.pixbuf_get_from_surface (surface, 0, 0, size, size);
}

public void rounded (Cairo.Context cr, double x, double y, double w, double h, double r) {
    cr.new_sub_path ();
    cr.arc (x + w - r, y + r, r, -Math.PI / 2, 0);
    cr.arc (x + w - r, y + h - r, r, 0, Math.PI / 2);
    cr.arc (x + r, y + h - r, r, Math.PI / 2, Math.PI);
    cr.arc (x + r, y + r, r, Math.PI, 3 * Math.PI / 2);
    cr.close_path ();
}

/* 1.2 MB */
public string human_size (int64 bytes) {
    return format_size ((uint64) bytes);
}

}
