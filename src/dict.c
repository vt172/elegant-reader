#include "dict.h"
#include <strings.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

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

/* ---- French: the Littré ---- */
/* A file as memory, so that a search reads only the few pages it lands on; NULL if absent or empty. */
static const char *map_file(const char *path, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    void *m = !fstat(fd, &st) && st.st_size > 0 ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (m == MAP_FAILED) return NULL;
    *len = (size_t)st.st_size;
    return m;
}
static void unmap(const char *m, size_t len) { if (m) munmap((void *)m, len); }
/* The line "key TAB rest" in a file sorted by key; returns a copy of rest. */
static char *line_of(const char *d, size_t len, const char *key) {
    size_t kl = strlen(key), lo = 0, hi = len;
    while (lo < hi) {
        size_t at = lo + (hi - lo) / 2;
        while (at > lo && d[at - 1] != '\n') at--;
        const char *nl = memchr(d + at, '\n', len - at), *end = nl ? nl : d + len;
        const char *tab = memchr(d + at, '\t', (size_t)(end - (d + at)));
        size_t n = tab ? (size_t)(tab - (d + at)) : (size_t)(end - (d + at));
        int c = memcmp(d + at, key, n < kl ? n : kl);
        if (!c) c = n < kl ? -1 : n > kl;
        if (!c) return tab ? xstrndup(tab + 1, (size_t)(end - tab - 1)) : NULL;
        if (c < 0) lo = (size_t)(end - d) + 1; else hi = at;
    }
    return NULL;
}
/* Lower case, accented letters too, and a plain apostrophe; punctuation at either end is dropped. */
static void fold(const char *s, char *out, int max) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < max - 4;) {
        if (p[0] == 0xE2 && p[1] == 0x80 && p[2] == 0x99) { out[n++] = '\''; p += 3; }
        else if (p[0] == 0xE2 && p[1]) { p += 3; }                      /* dashes, quotation marks */
        else if (p[0] == 0xC2 && p[1]) { p += 2; }                      /* guillemets, hard spaces */
        else if (p[0] == 0xC3 && p[1]) {
            out[n++] = (char)0xC3;
            out[n++] = (char)(p[1] >= 0x80 && p[1] <= 0x9E && p[1] != 0x97 ? p[1] + 0x20 : p[1]);
            p += 2;
        } else if (p[0] == 0xC5 && p[1] == 0x92) { out[n++] = (char)0xC5; out[n++] = (char)0x93; p += 2; }
        else if (*p < 0x80) { if (isalpha(*p) || ((*p == '-' || *p == '\'') && n)) out[n++] = (char)tolower(*p); p++; }
        else out[n++] = (char)*p++;
    }
    while (n && (out[n - 1] == '-' || out[n - 1] == '\'')) n--;
    out[n] = 0;
}
typedef struct { const char *index, *forms; size_t ilen, flen; FILE *dict; } Littre;
static void add_head(const Littre *l, const char *head, Entry *e, Str *out) {
    char *at = line_of(l->index, l->ilen, head);
    if (!at) return;
    long off, n;
    if (sscanf(at, "%ld\t%ld", &off, &n) == 2 && n > 0 && n < 400000) {
        char *t = xrealloc(NULL, (size_t)n);
        if (!fseek(l->dict, off, SEEK_SET) && fread(t, 1, (size_t)n, l->dict) == (size_t)n) {
            if (!e->word) e->word = xstrdup(head);
            else { str_add(out, "\x03", 1); str_add(out, head, strlen(head)); str_add(out, "\n", 1); }
            str_add(out, t, (int)n);
        }
        free(t);
    }
    free(at);
}
/* What the word is a form of, commonest first, then the headword spelt just so. */
static bool gather(const Littre *l, const char *word, Entry *e, Str *out) {
    char *forms = l->forms ? line_of(l->forms, l->flen, word) : NULL;
    bool own = false;
    int shown = 0;
    for (char *h = forms, *next; h && shown < 3; h = next, shown++) {
        next = strchr(h, '\t');
        if (next) *next++ = 0;
        if (!strcmp(h, word)) own = true;
        add_head(l, h, e, out);
    }
    if (!own) add_head(l, word, e, out);
    free(forms);
    return e->word != NULL;
}
/* The word, then without an elided article or pronoun: l'homme, qu'il, jusqu'ici. */
static bool gather_elided(const Littre *l, const char *word, Entry *e, Str *out) {
    if (gather(l, word, e, out)) return true;
    static const char *const elided[] = {"l'", "d'", "j'", "m'", "t'", "s'", "c'", "n'", "qu'", "lorsqu'",
                                         "puisqu'", "jusqu'", "quoiqu'"};
    for (size_t i = 0; i < sizeof elided / sizeof *elided; i++) {
        size_t n = strlen(elided[i]);
        if (!strncmp(word, elided[i], n) && word[n]) return gather(l, word + n, e, out);
    }
    return false;
}
Entry dict_lookup_fr(const char *dir, const char *word) {
    Entry e = {0};
    Littre l = {0};
    char path[1100];
    snprintf(path, sizeof path, "%s/littre.index", dir);
    const char *index = map_file(path, &l.ilen);
    snprintf(path, sizeof path, "%s/littre.dict", dir);
    l.dict = index ? fopen(path, "rb") : NULL;
    if (l.dict) {
        snprintf(path, sizeof path, "%s/littre.forms", dir);
        const char *forms = map_file(path, &l.flen);
        l.index = index; l.forms = forms;
        char w[96];
        fold(word, w, sizeof w);
        Str out = {0};
        if (!gather_elided(&l, w, &e, &out)) {
            char *dash = strchr(w, '-');                    /* dit-il, donne-le-moi */
            if (dash) {
                char first[96];
                snprintf(first, sizeof first, "%.*s", (int)(dash - w), w);
                gather_elided(&l, first, &e, &out);
            }
        }
        if (e.word) e.text = out.d;
        else { e.word = xstrdup(w); free(out.d); }
        fclose(l.dict);
        unmap(forms, l.flen);
    }
    unmap(index, l.ilen);
    return e;
}

/* A book's own mark is often missing or wrong, so count the little words French cannot do without.
   Those it shares with Spanish or Italian (de, la, le, que) are left out; a French page is about
   one in five of the rest. */
int dict_french(char *const *paras, int n) {
    static const char *const little = " les des une et est dans qui elle pas avec au du je vous nous mais ses lui cette "
                                      "\xc3\xa9tait il ce aux sont leur ";
    int words = 0, hits = 0;
    for (int i = 0; i < n && words < 600; i++)
        for (const unsigned char *p = (const unsigned char *)paras[i]; *p && words < 600;) {
            char w[24] = " ";
            int len = 1;
            while (*p < 0x80 ? isalpha(*p) != 0 : *p == 0xC3 && p[1]) {
                int bytes = *p < 0x80 ? 1 : 2;
                if (len + bytes < 22) { w[len] = (char)tolower(*p); if (bytes == 2) w[len + 1] = (char)p[1]; len += bytes; }
                p += bytes;
            }
            if (len == 1) { p++; continue; }
            w[len] = ' '; w[len + 1] = 0;
            words++;
            if (len > 2 && strstr(little, w)) hits++;
        }
    if (words < 30) return -1;
    return hits * 100 >= words * 10;
}
