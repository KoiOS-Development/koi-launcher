/* Three CSS layers above the GTK theme: data/launcher.css (built in), the
 * corner radii taken from the theme (radii_css), then
 * ~/.config/koi-launcher/gtk.css, reloaded whenever it's saved. */
namespace KoiLauncher {

public class Style : Object {
    private Gtk.CssProvider user = new Gtk.CssProvider ();
    private Gtk.CssProvider radii = new Gtk.CssProvider ();
    private FileMonitor? monitor;
    private File user_file;

    public Style () {
        var screen = Gdk.Screen.get_default ();
        var builtin = new Gtk.CssProvider ();
        builtin.load_from_resource ("/org/koi/launcher/launcher.css");
        Gtk.StyleContext.add_provider_for_screen (screen, builtin,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION);
        Gtk.StyleContext.add_provider_for_screen (screen, radii,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
        Gtk.StyleContext.add_provider_for_screen (screen, user,
            Gtk.STYLE_PROVIDER_PRIORITY_USER + 1);
        load_radii ();
        /* A new theme's styles apply after the notify: read them after. */
        Gtk.Settings.get_default ().notify["gtk-theme-name"].connect (() => {
            Idle.add (() => {
                load_radii ();
                return Source.REMOVE;
            });
        });

        user_file = File.new_build_filename (Environment.get_user_config_dir (),
            "koi-launcher", "gtk.css");
        user.parsing_error.connect ((section, error) => {
            warning ("%s:%u: %s", user_file.get_path (),
                section.get_start_line () + 1, error.message);
        });
        /* A file can only be watched if its folder exists. */
        DirUtils.create_with_parents (user_file.get_parent ().get_path (), 0755);
        try {
            monitor = user_file.monitor_file (FileMonitorFlags.NONE);
            monitor.changed.connect (() => load_user ());
        } catch (Error e) {
            warning ("can't watch %s: %s", user_file.get_path (), e.message);
        }
        load_user ();
    }

    /* The launcher has no radius of its own: the frame and the actions
     * panel float like a popover, so they take the theme's popover radius;
     * rows, key caps, pills and fields take its button radius. A theme
     * without them gets square corners. */
    private void load_radii () {
        try {
            radii.load_from_data (radii_css (theme_radius (new Gtk.Popover (null)),
                                             theme_radius (new Gtk.Button ())));
        } catch (Error e) {
            warning ("radii: %s", e.message);
        }
    }

    /* GTK 3 only reports the radius as "border-radius" (an int). */
    private static int theme_radius (Gtk.Widget probe) {
        var ctx = probe.get_style_context ();
        var r = (int) ctx.get_property ("border-radius", ctx.get_state ());
        probe.destroy ();
        return int.max (r, 0);
    }

    private static string radii_css (int surface, int control) {
        return """
window.composited .launcher,
window.frosted .launcher,
.launcher .actions-panel {
  border-radius: %dpx;
}
.launcher entry.query {
  border-radius: %dpx %dpx 0 0;
}
.launcher .footer {
  border-radius: 0 0 %dpx %dpx;
}
.launcher list row.result,
.launcher list.actions row,
.launcher label.key,
.launcher .scope-pill,
.launcher row label.alias,
.launcher .form entry,
.launcher combobox.filter button,
.launcher .footer button.footer-button {
  border-radius: %dpx;
}
""".printf (surface, surface, surface, surface, surface, control);
    }

    private void load_user () {
        try {
            if (user_file.query_exists ())
                user.load_from_file (user_file);
            else
                user.load_from_data ("");
        } catch (Error e) {
            warning ("%s: %s", user_file.get_path (), e.message);
        }
    }
}

}
