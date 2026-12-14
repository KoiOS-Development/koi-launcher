/* Match scores in [0, 1]; 0 means no match. Tiers, best first:
 * exact, prefix, word prefix ("code" in "Visual Studio Code"), substring,
 * then subsequence ("vsc"), scored by how many query letters start words
 * or follow the previous match. */
namespace KoiLauncher.Fuzzy {

public double score (string query, string text) {
    return score_folded (query.casefold (), text.casefold ());
}

/* For many texts at once: query and text already casefold()ed. */
public double score_folded (string q, string t) {
    if (q == "" || t == "")
        return 0;

    if (t == q)
        return 1.0;
    if (t.has_prefix (q))
        return 0.9 + 0.05 * q.length / t.length;
    var at = t.index_of (q);
    if (at > 0) {
        if (is_separator (t[at - 1]))
            return 0.8;
        /* "f" inside any word is noise. */
        return q.char_count () >= 2 ? 0.6 : 0;
    }

    var qc = chars (q);
    if (qc.length < 2)
        return 0;
    var tc = chars (t);
    double bonus = 0;
    int ti = 0, last = -2;
    foreach (var c in qc) {
        if (c == ' ')
            continue;
        while (ti < tc.length && tc[ti] != c)
            ti++;
        if (ti == tc.length)
            return 0;
        if (ti == 0 || !tc[ti - 1].isalnum ())
            bonus += 1.0;
        else if (ti == last + 1)
            bonus += 0.5;
        last = ti;
        ti++;
    }
    return 0.15 + 0.4 * bonus / qc.length;
}

private bool is_separator (char c) {
    return c == ' ' || c == '-' || c == '_' || c == '.' || c == '/' || c == '(';
}

private unichar[] chars (string s) {
    unichar[] result = {};
    int i = 0;
    unichar c;
    while (s.get_next_char (ref i, out c))
        result += c;
    return result;
}

}
