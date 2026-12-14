/* Lock, log out, suspend, restart, shut down. Inside an Xfce session these
 * go through Xfce (xflock4, xfce4-session-logout) so it can save the
 * session; elsewhere through logind. */
namespace KoiLauncher {

public class SystemProvider : Object, Provider {
    private class Command {
        public string id;
        public string title;
        public string icon;
        public string[] keywords;
        public string[] argv;
        public bool confirm;
    }

    private GenericArray<Command> commands = new GenericArray<Command> ();

    public SystemProvider () {
        var desktop = (Environment.get_variable ("XDG_CURRENT_DESKTOP") ?? "").up ();
        var xfce = "XFCE" in desktop && have_program ("xfce4-session-logout");
        string[] logout = {};
        if (xfce)
            logout = { "xfce4-session-logout", "--logout" };
        else if (Environment.get_variable ("NIRI_SOCKET") != null)
            logout = { "niri", "msg", "action", "quit", "--skip-confirmation" };
        else if (Environment.get_variable ("XDG_SESSION_ID") != null)
            logout = { "loginctl", "terminate-session", Environment.get_variable ("XDG_SESSION_ID") };

        add ("lock", "Lock Screen", "system-lock-screen", { "lock" },
            xfce && have_program ("xflock4") ? new string[] { "xflock4" }
                                             : new string[] { "loginctl", "lock-session" },
            false);
        if (logout.length > 0)
            add ("logout", "Log Out", "system-log-out", { "logout", "sign out", "log off", "exit" }, logout, true);
        add ("suspend", "Suspend", "system-suspend", { "sleep", "standby" },
            xfce ? new string[] { "xfce4-session-logout", "--suspend" }
                 : new string[] { "systemctl", "suspend" },
            false);
        add ("restart", "Restart", "system-reboot", { "reboot" },
            xfce ? new string[] { "xfce4-session-logout", "--reboot" }
                 : new string[] { "systemctl", "reboot" },
            true);
        add ("shutdown", "Shut Down", "system-shutdown", { "power off", "poweroff", "turn off", "halt" },
            xfce ? new string[] { "xfce4-session-logout", "--halt" }
                 : new string[] { "systemctl", "poweroff" },
            true);
    }

    private void add (string id, string title, string icon, string[] keywords,
                      string[] argv, bool confirm) {
        var c = new Command ();
        c.id = id;
        c.title = title;
        c.icon = icon;
        c.keywords = keywords;
        c.argv = argv;
        c.confirm = confirm;
        commands.add (c);
    }

    public void search (string query, GenericArray<Item> results) {
        for (int i = 0; i < commands.length; i++) {
            var c = commands[i];
            var s = Fuzzy.score (query, c.title);
            foreach (var keyword in c.keywords)
                s = double.max (s, 0.85 * Fuzzy.score (query, keyword));
            if (s > 0) {
                var item = make_item (c);
                item.score = s;
                results.add (item);
            }
        }
    }

    public void browse (GenericArray<Item> results) {
        for (int i = 0; i < commands.length; i++)
            results.add (make_item (commands[i]));
    }

    public Item? lookup (string id) {
        for (int i = 0; i < commands.length; i++)
            if ("system:" + commands[i].id == id)
                return make_item (commands[i]);
        return null;
    }

    /* A new Item each time: browse() and "Recent" may show the same
     * command under different sections. */
    private Item make_item (Command c) {
        var item = new Item ("system:" + c.id, c.title);
        string[] icons = { c.icon, c.icon + "-symbolic" };
        /* Adwaita has no suspend icon. */
        if (c.id == "suspend")
            icons += "weather-clear-night-symbolic";
        item.icon = new ThemedIcon.from_names (icons);
        item.accessory = "System";
        item.section = "System";
        var argv = c.argv;
        var action = item.add (new ItemAction (c.title, () => spawn (argv)));
        if (c.confirm)
            action.confirmed ();
        return item;
    }
}

}
