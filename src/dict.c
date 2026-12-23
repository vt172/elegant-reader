#include "dict.h"
#include <strings.h>

static long b64(const char *s, const char *end) {
    static const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    long v = 0;
    for (; s < end; s++) { const char *p = strchr(a, *s); if (!p || !*s) break; v = v * 64 + (p - a); }
    return v;
}
/* Every index line for `word` (up to four), concatenated. */
static char *find(const char *index, size_t len, FILE *dict, const char *word) {
    size_t wl = strlen(word);
    Str out = {0}; int hits = 0;
    for (const char *p = index, *end = index + len; p < end && hits < 4;) {
        const char *nl = memchr(p, '\n', end - p);
        if (!nl) nl = end;
        if ((size_t)(nl - p) > wl && p[wl] == '\t' && !strncasecmp(p, word, wl)) {
            const char *a = p + wl + 1, *b = memchr(a, '\t', nl - a);
            if (b) {
                long off = b64(a, b), n = b64(b + 1, nl);
                if (n > 0 && n < 200000) {
                    char *t = xrealloc(NULL, n);
                    if (!fseek(dict, off, SEEK_SET) && fread(t, 1, n, dict) == (size_t)n) { str_add(&out, t, n); hits++; }
                    free(t);
                }
            }
        }
        p = nl + 1;
    }
    return out.d;
}
static const char *part_of_speech(const char *s) {
    static const struct { const char *abbr, *name; } pos[] = {
        {"v.", "verb"}, {"n.", "noun"}, {"adv.", "adverb"}, {"a.", "adjective"}, {"prep.", "preposition"},
        {"conj.", "conjunction"}, {"pron.", "pronoun"}, {"interj.", "interjection"}, {"p.", "participle"},
        {"imp.", "past tense"}};
    for (size_t i = 0; i < sizeof pos / sizeof *pos; i++)
        if (!strncmp(s, pos[i].abbr, strlen(pos[i].abbr))) return pos[i].name;
    return NULL;
}
static void close_para(Str *out, Str *para) {
    if (!para->n) return;
    char *credit = strstr(para->d, " --");               /* "... wight. --Chaucer." */
    if (credit && strlen(credit) < 40 && credit > para->d) para->n = credit - para->d, para->d[para->n] = 0;
    str_add(out, para->d, para->n);
    str_add(out, "\n", 1);
    para->n = 0; para->d[0] = 0;
}
/* GCIDE is 1913 Webster: keep the senses, drop pronunciation, etymology, notes and quotations. */
static char *clean(const char *raw) {
    Str flat = {0}; str_add(&flat, "", 0);
    int depth = 0;
    for (const char *p = raw; *p; p++) {
        if (*p == '[') depth++;
        else if (*p == ']' && depth) depth--;
        else if (*p == '\n' || (!depth && *p != '{' && *p != '}' && *p != '\r')) str_add(&flat, p, 1);
    }
    Str out = {0}, para = {0}; str_add(&out, "", 0); str_add(&para, "", 0);
    bool note = false;
    int open = 0;                                      /* pronunciation still unfinished */
    for (char *line = flat.d, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        int indent = 0;
        while (line[indent] == ' ') indent++;
        char *s = line + indent;
        size_t n = strlen(s);
        while (n && s[n - 1] == ' ') s[--n] = 0;
        if (!n) { close_para(&out, &para); note = false; open = 0; continue; }
        if (open > 0) {
            for (char *q = s; *q; q++) open += *q == '(' ? 1 : *q == ')' ? -1 : 0;
            continue;
        }
        if (!indent && strchr(s, '\\')) {                    /* "Appall \Ap*pall\"\\, v. t." */
            close_para(&out, &para);
            const char *after = strchr(strchr(s, '\\') + 1, '\\');
            after = after ? after + 1 : "";
            for (const char *q = after; *q; q++) open += *q == '(' ? 1 : *q == ')' ? -1 : 0;
            while (*after == ' ' || *after == ',') after++;
            if (*after == '(') { const char *e = strchr(after, ')'); if (e) after = e + 1; }
            while (*after == ' ' || *after == ',') after++;
            const char *name = part_of_speech(after);
            if (name) { str_add(&out, "\x01", 1); str_add(&out, name, strlen(name)); str_add(&out, "\n", 1); }
            continue;
        }
        if (indent >= 9 || note) continue;               /* quotations are set further in */
        if (!strncmp(s, "Note:", 5)) { close_para(&out, &para); note = true; continue; }
        if (isdigit((unsigned char)*s) || !strncmp(s, "Syn:", 4)) close_para(&out, &para);
        if (!strncmp(s, "Syn:", 4)) { str_add(&para, "Synonyms:", 9); s += 4; }
        else if (para.n) str_add(&para, " ", 1);
        str_add(&para, s, strlen(s));
    }
    close_para(&out, &para);
    free(flat.d); free(para.d);
    return out.d;
}
Entry dict_lookup(const char *dir, const char *word) {
    Entry e = {0};
    char w[64];
    int n = 0;
    for (const char *p = word; *p && n < 60; p++) w[n++] = (char)tolower((unsigned char)*p);
    w[n] = 0;
    e.word = xstrdup(w);
    char path[1024];
    snprintf(path, sizeof path, "%s/gcide.index", dir);
    size_t len; char *index = read_file(path, &len);
    snprintf(path, sizeof path, "%s/gcide.dict", dir);
    FILE *f = fopen(path, "rb");
    if (index && f) {
        /* try the word, then plain English endings */
        static const struct { const char *end, *put; } rule[] = {
            {"", ""}, {"'s", ""}, {"\xE2\x80\x99s", ""}, {"ies", "y"}, {"es", ""}, {"s", ""},
            {"ied", "y"}, {"ed", ""}, {"ed", "e"}, {"ing", ""}, {"ing", "e"}, {"ly", ""}, {"er", ""}, {"est", ""}};
        for (size_t i = 0; i < sizeof rule / sizeof *rule && !e.text; i++) {
            int el = strlen(rule[i].end);
            if (n - el < 2 || strcmp(w + n - el, rule[i].end)) continue;
            char t[80];
            snprintf(t, sizeof t, "%.*s%s", n - el, w, rule[i].put);
            char *raw = find(index, len, f, t);
            if (raw) { e.text = clean(raw); free(raw); free(e.word); e.word = xstrdup(t); }
        }
    }
    if (f) fclose(f);
    free(index);
    return e;
}
