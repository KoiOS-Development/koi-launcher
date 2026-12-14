/* Installed applications (.desktop files), refreshed when they change. */
namespace KoiLauncher {

public class AppsProvider : Object, Provider {
    private GenericArray<DesktopAppInfo> apps = new GenericArray<DesktopAppInfo> ();
    private AppInfoMonitor monitor;

    public AppsProvider () {
        monitor = AppInfoMonitor.get ();
        monitor.changed.connect (load);
        load ();
    }

    private void load () {
        var list = new GenericArray<DesktopAppInfo> ();
        var all = AppInfo.get_all ();
        foreach (var info in all) {
            var app = info as DesktopAppInfo;
            if (app != null && app.should_show () && app.get_id () != null
                && app.get_id () != "org.koi.Launcher.desktop")
                list.add (app);
        }
        list.sort ((a, b) => a.get_display_name ().collate (b.get_display_name ()));
        apps = list;
    }

    public void search (string query, GenericArray<Item> results) {
        for (int i = 0; i < apps.length; i++) {
            var app = apps[i];
            var s = Fuzzy.score (query, app.get_display_name ());
            var generic = app.get_generic_name ();
            if (generic != null)
                s = double.max (s, 0.8 * Fuzzy.score (query, generic));
            foreach (unowned string keyword in app.get_keywords ())
                s = double.max (s, 0.7 * Fuzzy.score (query, keyword));
            var exec = app.get_executable ();
            if (exec != null)
                s = double.max (s, 0.7 * Fuzzy.score (query, Path.get_basename (exec)));
            if (s > 0) {
                var item = make_item (app);
                item.score = s;
                results.add (item);
            }
        }
    }

    public void browse (GenericArray<Item> results) {
        for (int i = 0; i < apps.length; i++)
            results.add (make_item (apps[i]));
    }

    public Item? lookup (string id) {
        if (!id.has_prefix ("app:"))
            return null;
        DesktopAppInfo? app = new DesktopAppInfo (id.substring (4));
        if (app == null || !app.should_show ())
            return null;
        return make_item (app);
    }

    private Item make_item (DesktopAppInfo app) {
        var item = new Item ("app:" + app.get_id (), app.get_display_name ());
        item.subtitle = app.get_generic_name ();
        item.icon = app.get_icon ();
        item.accessory = "Application";
        item.section = "Applications";
        item.add (new ItemAction ("Open Application", () => {
            app.launch (null, launch_context ());
        }));
        /* Desktop actions: "New Private Window", ... */
        foreach (unowned string name in app.list_actions ()) {
            var action = name;
            item.add (new ItemAction (app.get_action_name (action), () => {
                app.launch_action (action, launch_context ());
            }));
        }
        var file = app.get_filename ();
        if (file != null) {
            item.add (new ItemAction ("Show in File Manager", () => {
                open_uri (File.new_for_path (Path.get_dirname (file)).get_uri ());
            }));
            item.add (new ItemAction ("Copy Desktop File Path", () => copy_text (file))
                .with_shortcut (Gdk.Key.c, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        }
        return item;
    }
}

}
