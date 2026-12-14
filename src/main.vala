/* koi-launcher: a keyboard-first launcher in the spirit of Raycast.
 * One instance per session: running it again shows or hides the window,
 * so bind the plain command to a key. See README.md. */
namespace KoiLauncher {

int main (string[] args) {
    var app = new Gtk.Application ("org.koi.Launcher", ApplicationFlags.DEFAULT_FLAGS);
    app.add_main_option ("background", 'b', OptionFlags.NONE, OptionArg.NONE,
        "Start hidden (for autostart), so the first toggle is instant", null);
    app.add_main_option ("run", 'r', OptionFlags.NONE, OptionArg.STRING,
        "Run an item's main action by id (what hotkeys call)", "ID");

    bool start_hidden = false;
    string? pending_run = null;
    Style? style = null;
    LauncherWindow? window = null;

    /* --run <id>: in the running instance if there is one. */
    var run_item = new SimpleAction ("run-item", VariantType.STRING);
    run_item.activate.connect ((parameter) => {
        if (window == null) {
            start_hidden = true;
            app.activate ();
        }
        window.run_id (parameter.get_string ());
    });
    app.add_action (run_item);

    app.handle_local_options.connect ((options) => {
        var run = options.lookup_value ("run", VariantType.STRING);
        if (!options.contains ("background") && run == null)
            return -1;
        try {
            app.register ();
        } catch (Error e) {
            printerr ("koi-launcher: %s\n", e.message);
            return 1;
        }
        if (app.is_remote) {
            if (run != null)
                app.activate_action ("run-item", run);
            /* With --background alone: already running, nothing to do. */
            return 0;
        }
        start_hidden = true;
        if (run != null)
            pending_run = run.get_string ();
        return -1;
    });

    app.activate.connect (() => {
        if (window == null) {
            /* Stay alive while the window is hidden. */
            app.hold ();
            style = new Style ();
            window = new LauncherWindow (app);
            if (pending_run != null) {
                var id = pending_run;
                pending_run = null;
                window.run_id (id);
            }
            if (start_hidden)
                return;
        }
        window.toggle ();
    });

    return app.run (args);
}

}
