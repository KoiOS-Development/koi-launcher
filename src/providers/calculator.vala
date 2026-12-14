/* Arithmetic ("2^10 / 4", "sqrt(2) * pi"; needs an operator or function,
 * so plain numbers don't trigger it), unit conversions (units.vala) and
 * date maths (dates.vala). */
namespace KoiLauncher {

public class CalculatorProvider : Object, Provider {
    public void search (string query, GenericArray<Item> results) {
        double value;
        string text;
        if (Units.convert (query, out value, out text)) {
            var number = Units.format (value);
            var item = answer_item (text, query, "accessories-calculator");
            item.add (new ItemAction ("Copy Answer", () => copy_text (text)));
            item.add (new ItemAction ("Copy Number", () => copy_text (number)));
            results.add (item);
            return;
        }
        var date = Dates.evaluate (query);
        if (date != null) {
            var item = answer_item (date.title, date.subtitle, "x-office-calendar");
            var title = date.title;
            item.add (new ItemAction ("Copy Answer", () => copy_text (title)));
            if (date.iso != "") {
                var iso = date.iso;
                item.add (new ItemAction ("Copy ISO Date", () => copy_text (iso)));
            }
            results.add (item);
            return;
        }
        if (!Calc.evaluate (query, out value))
            return;
        var answer = Calc.format (value);
        var item = answer_item (answer, query, "accessories-calculator");
        item.add (new ItemAction ("Copy Answer", () => copy_text (answer)));
        item.add (new ItemAction ("Copy Expression", () => copy_text ("%s = %s".printf (query, answer))));
        results.add (item);
    }

    private static Item answer_item (string title, string subtitle, string icon) {
        var item = new Item ("calculator", title);
        item.subtitle = subtitle;
        item.icon = new ThemedIcon.from_names ({ icon, icon + "-symbolic", "accessories-calculator" });
        item.accessory = "Calculator";
        item.section = "Calculator";
        item.group = Group.TOP;
        item.remember = false;
        item.customizable = false;
        item.style = "calculator";
        return item;
    }
}

namespace Calc {

errordomain CalcError { SYNTAX }

/* Recursive descent over ASCII:
 *   expr   = term   (("+" | "-") term)*
 *   term   = unary  (("*" | "/" | "%") unary)*
 *   unary  = ("-" | "+") unary | power
 *   power  = atom ("^" unary)?          right-associative
 *   atom   = number | "(" expr ")" | name | name "(" expr ")"  */
private class Parser {
    private string s;
    private int pos;
    /* Saw an operator or function: worth showing as a result. */
    public bool operated;

    public Parser (string s) {
        this.s = s;
    }

    public double parse () throws CalcError {
        var v = expr ();
        skip ();
        if (pos < s.length)
            throw new CalcError.SYNTAX ("trailing input");
        return v;
    }

    private void skip () {
        while (pos < s.length && s[pos] == ' ')
            pos++;
    }

    private bool eat (char c) {
        skip ();
        if (pos < s.length && s[pos] == c) {
            pos++;
            return true;
        }
        return false;
    }

    private double expr () throws CalcError {
        var v = term ();
        while (true) {
            if (eat ('+'))
                v += term ();
            else if (eat ('-'))
                v -= term ();
            else
                return v;
            operated = true;
        }
    }

    private double term () throws CalcError {
        var v = unary ();
        while (true) {
            if (eat ('*'))
                v *= unary ();
            else if (eat ('/'))
                v /= unary ();
            else if (eat ('%'))
                v = Math.fmod (v, unary ());
            else
                return v;
            operated = true;
        }
    }

    private double unary () throws CalcError {
        if (eat ('-'))
            return -unary ();
        if (eat ('+'))
            return unary ();
        return power ();
    }

    private double power () throws CalcError {
        var base_value = atom ();
        if (eat ('^')) {
            operated = true;
            return Math.pow (base_value, unary ());
        }
        return base_value;
    }

    private double atom () throws CalcError {
        skip ();
        if (eat ('(')) {
            var v = expr ();
            if (!eat (')'))
                throw new CalcError.SYNTAX ("missing )");
            return v;
        }
        var start = pos;
        if (pos < s.length && (s[pos].isdigit () || s[pos] == '.')) {
            while (pos < s.length && (s[pos].isdigit () || s[pos] == '.'))
                pos++;
            double v;
            if (!double.try_parse (s.substring (start, pos - start), out v))
                throw new CalcError.SYNTAX ("bad number");
            return v;
        }
        while (pos < s.length && s[pos].isalpha ())
            pos++;
        var name = s.substring (start, pos - start).down ();
        switch (name) {
        case "pi": return Math.PI;
        case "tau": return 2 * Math.PI;
        case "e": return Math.E;
        case "":
            throw new CalcError.SYNTAX ("expected a value");
        }
        if (!eat ('('))
            throw new CalcError.SYNTAX ("unknown name");
        var x = expr ();
        if (!eat (')'))
            throw new CalcError.SYNTAX ("missing )");
        operated = true;
        switch (name) {
        case "sqrt": return Math.sqrt (x);
        case "cbrt": return Math.cbrt (x);
        case "abs": return x.abs ();
        case "sin": return Math.sin (x);
        case "cos": return Math.cos (x);
        case "tan": return Math.tan (x);
        case "asin": return Math.asin (x);
        case "acos": return Math.acos (x);
        case "atan": return Math.atan (x);
        case "ln": return Math.log (x);
        case "log": return Math.log10 (x);
        case "exp": return Math.exp (x);
        case "floor": return Math.floor (x);
        case "ceil": return Math.ceil (x);
        case "round": return Math.round (x);
        }
        throw new CalcError.SYNTAX ("unknown function");
    }
}

/* need_operator: plain numbers ("42") don't count as a calculation. */
public bool evaluate (string text, out double value, bool need_operator = true) {
    value = 0;
    /* "×" and "÷" from copied text; "," as a decimal comma. */
    var source = text.replace ("×", "*").replace ("÷", "/").replace (",", ".").strip ();
    if (source == "")
        return false;
    var parser = new Parser (source);
    try {
        value = parser.parse ();
    } catch (CalcError e) {
        return false;
    }
    return (parser.operated || !need_operator) && value.is_finite ();
}

public string format (double v) {
    if (v == Math.floor (v) && v.abs () < 1e15)
        return "%.0f".printf (v == 0 ? 0 : v);
    var buffer = new char[double.DTOSTR_BUF_SIZE];
    return v.format (buffer, "%.12g");
}

}

}
