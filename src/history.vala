/* What was used, how often and when: ranks results ("frecency") and fills
 * the "Recent" section. Stored in $XDG_DATA_HOME/koi-launcher/history.ini,
 * one group per item id. */
namespace KoiLauncher {

public class History : Object {
    private KeyFile file = new KeyFile ();
    private string path;

    public History () {
        path = Path.build_filename (Environment.get_user_data_dir (),
            "koi-launcher", "history.ini");
        try {
            file.load_from_file (path, KeyFileFlags.NONE);
        } catch (Error e) {
            /* First run. */
        }
    }

    public void used (string id) {
        file.set_integer (id, "count", count (id) + 1);
        file.set_int64 (id, "last", get_real_time () / 1000000);
        try {
            DirUtils.create_with_parents (Path.get_dirname (path), 0755);
            file.save_to_file (path);
        } catch (Error e) {
            warning ("can't save %s: %s", path, e.message);
        }
    }

    /* 0..1: grows with use, halves after about two weeks without. */
    public double boost (string id) {
        if (!file.has_group (id))
            return 0;
        int64 last = 0;
        try {
            last = file.get_int64 (id, "last");
        } catch (Error e) {}
        var days = (get_real_time () / 1000000 - last) / 86400.0;
        var uses = double.min (1.0, Math.log2 (1 + count (id)) / 4.0);
        return uses / (1 + days / 14.0);
    }

    /* The n ids with the highest boost; only those starting with `only`,
     * and none starting with `skip`. */
    public string[] recent (int n, string? only, string? skip) {
        var groups = file.get_groups ();
        var ids = new GenericArray<string> ();
        foreach (var id in groups)
            if ((only == null || id.has_prefix (only)) && (skip == null || !id.has_prefix (skip)))
                ids.add (id);
        ids.sort_with_data ((a, b) => {
            var d = boost (b) - boost (a);
            return d > 0 ? 1 : (d < 0 ? -1 : 0);
        });
        string[] result = {};
        for (int i = 0; i < ids.length && i < n; i++)
            result += ids[i];
        return result;
    }

    private int count (string id) {
        try {
            return file.get_integer (id, "count");
        } catch (Error e) {
            return 0;
        }
    }
}

}
