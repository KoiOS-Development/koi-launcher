/* "> command": run a shell command, quietly or in a terminal. */
namespace KoiLauncher {

public class ShellProvider : Object, Provider {
    public void search (string query, GenericArray<Item> results) {
        if (!query.has_prefix (">"))
            return;
        var command = query.substring (1).strip ();
        if (command == "")
            return;
        var item = new Item ("shell", command);
        item.subtitle = "Run shell command";
        item.icon = new ThemedIcon.from_names ({ "utilities-terminal", "utilities-terminal-symbolic" });
        item.accessory = "Shell";
        item.section = "Shell";
        item.group = Group.TOP;
        item.remember = false;
        item.add (new ItemAction ("Run", () => spawn ({ "sh", "-c", command })));
        item.add (new ItemAction ("Run in Terminal", () => spawn (terminal_argv (command))));
        item.add (new ItemAction ("Copy Command", () => copy_text (command))
            .with_shortcut (Gdk.Key.c, Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK));
        results.add (item);
    }

    /* The terminal stays open with a shell after the command ends. */
    private static string[] terminal_argv (string command) {
        var script = command + "; exec \"${SHELL:-sh}\"";
        if (have_program ("xfce4-terminal"))
            return { "xfce4-terminal", "-x", "sh", "-c", script };
        return { "x-terminal-emulator", "-e", "sh", "-c", script };
    }
}

}
