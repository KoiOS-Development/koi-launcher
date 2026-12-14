/* A small form shown in place of the results (Create Quicklink, Set Alias,
 * Set Hotkey, a quicklink's argument). */
namespace KoiLauncher {

public class FormField : Object {
    public string key;
    public string label;
    public string value;
    public string placeholder;
    /* Records a key combination instead of text. */
    public bool hotkey;

    public FormField (string key, string label, string value = "", string placeholder = "") {
        this.key = key;
        this.label = label;
        this.value = value;
        this.placeholder = placeholder;
    }
}

/* Returns nothing on success; throws with a message to show otherwise. */
public delegate void FormSubmit (HashTable<string, string> values) throws Error;

public class Form : Object {
    public string title;
    public string submit_title;
    public GenericArray<FormField> fields = new GenericArray<FormField> ();
    /* Hide the launcher after submitting (opening a link); otherwise go
     * back to the results. */
    public bool hide_after;
    private FormSubmit func;

    public Form (string title, string submit_title, owned FormSubmit func) {
        this.title = title;
        this.submit_title = submit_title;
        this.func = (owned) func;
    }

    public FormField add (FormField field) {
        fields.add (field);
        return field;
    }

    public void submit (HashTable<string, string> values) throws Error {
        func (values);
    }
}

public errordomain LauncherError { INVALID }

}
