/* Two CSS layers above the GTK theme: data/launcher.css (built in), then
 * ~/.config/koi-launcher/gtk.css, reloaded whenever it's saved. */
namespace KoiLauncher {

public class Style : Object {
    private Gtk.CssProvider user = new Gtk.CssProvider ();
    private FileMonitor? monitor;
    private File user_file;

    public Style () {
        var screen = Gdk.Screen.get_default ();
        var builtin = new Gtk.CssProvider ();
        builtin.load_from_resource ("/org/koi/launcher/launcher.css");
        Gtk.StyleContext.add_provider_for_screen (screen, builtin,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION);
        Gtk.StyleContext.add_provider_for_screen (screen, user,
            Gtk.STYLE_PROVIDER_PRIORITY_USER + 1);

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
