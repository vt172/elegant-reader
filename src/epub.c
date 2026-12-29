#define _GNU_SOURCE            /* strcasestr */
/* EPUB reading. Publisher styling is ignored on purpose: the typography is ours. */
#include "epub.h"
#include "zip.h"
#include "text.h"
#include "image.h"

/* ---- a small forgiving XML scanner ---- */
typedef struct { const char *p; char name[32]; const char *attrs, *attrs_end, *at; bool close, selfclose; } Xml;

static int xml_next(Xml *x, Str *textout) {   /* 1 = tag, 0 = end; text before the tag goes to textout */
    for (;;) {
        const char *lt = strchr(x->p, '<');
        if (!lt) { if (textout) str_add(textout, x->p, strlen(x->p)); x->p += strlen(x->p); return 0; }
        if (textout) str_add(textout, x->p, lt - x->p);
        if (!strncmp(lt, "<!--", 4)) { const char *e = strstr(lt + 4, "-->"); if (!e) return 0; x->p = e + 3; continue; }
        const char *gt = lt + 1; char q = 0;
        while (*gt && (q || *gt != '>')) { if (q) { if (*gt == q) q = 0; } else if (*gt == '"' || *gt == '\'') q = *gt; gt++; }
        if (!*gt) return 0;
        x->p = gt + 1;
        if (lt[1] == '?' || lt[1] == '!') continue;
        const char *n = lt + 1;
        x->close = *n == '/'; if (x->close) n++;
        int len = 0;
        while (n < gt && !isspace((unsigned char)*n) && *n != '/' && len < 31) x->name[len++] = *n++;
        x->name[len] = 0;
        char *colon = strchr(x->name, ':');          /* drop namespace prefixes */
        if (colon) memmove(x->name, colon + 1, strlen(colon));
        x->at = lt;
        x->attrs = n; x->attrs_end = gt; x->selfclose = gt[-1] == '/';
        return 1;
    }
}

static void add_cp(Str *s, uint32_t c) {
    char b[4]; int n;
    if (c < 0x80) { b[0] = c; n = 1; }
    else if (c < 0x800) { b[0] = 0xC0 | (c >> 6); b[1] = 0x80 | (c & 63); n = 2; }
    else if (c < 0x10000) { b[0] = 0xE0 | (c >> 12); b[1] = 0x80 | ((c >> 6) & 63); b[2] = 0x80 | (c & 63); n = 3; }
    else { b[0] = 0xF0 | (c >> 18); b[1] = 0x80 | ((c >> 12) & 63); b[2] = 0x80 | ((c >> 6) & 63); b[3] = 0x80 | (c & 63); n = 4; }
    str_add(s, b, n);
}
/* Appends s[0..n) to out, resolving entities and collapsing white space. */
static void decode(Str *out, const char *s, int n) {
    static const struct { const char *n; uint32_t c; } ent[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0},
        {"mdash", 0x2014}, {"ndash", 0x2013}, {"lsquo", 0x2018}, {"rsquo", 0x2019},
        {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"hellip", 0x2026}, {"eacute", 0xE9}};
    for (int i = 0; i < n; i++) {
        unsigned char c = s[i];
        if (c == '&') {
            const char *semi = memchr(s + i, ';', n - i);
            if (semi && semi - (s + i) <= 10) {
                const char *e = s + i + 1; int el = semi - e; uint32_t cp = 0;
                if (*e == '#') cp = e[1] == 'x' ? strtoul(e + 2, NULL, 16) : strtoul(e + 1, NULL, 10);
                else for (size_t k = 0; k < sizeof ent / sizeof *ent; k++)
                    if ((int)strlen(ent[k].n) == el && !memcmp(ent[k].n, e, el)) cp = ent[k].c;
                if (cp > PARA_MARKS) { add_cp(out, cp); i = semi - s; continue; }
            }
        }
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
            if (out->n && out->d[out->n - 1] != ' ') str_add(out, " ", 1);
        } else if (c >= 32) str_add(out, (const char *)&s[i], 1);
    }
}

static char *attr(const Xml *x, const char *key) {
    size_t kl = strlen(key);
    for (const char *p = x->attrs; p + kl < x->attrs_end; p++) {
        if (strncmp(p, key, kl) || (p > x->attrs && !isspace((unsigned char)p[-1]))) continue;
        const char *q = p + kl;
        while (isspace((unsigned char)*q)) q++;
        if (*q++ != '=') continue;
        while (isspace((unsigned char)*q)) q++;
        char quote = *q++;
        const char *end = memchr(q, quote, x->attrs_end - q);
        if (!end) return NULL;
        Str s = {0}; str_add(&s, "", 0); decode(&s, q, end - q);
        return s.d;
    }
    return NULL;
}

/* "OEBPS/content.opf" + "../x%20y.html" -> a zip member name */
static char *resolve(const char *base, const char *href) {
    char full[1024];
    const char *slash = strrchr(base, '/');
    snprintf(full, sizeof full, "%.*s%s", slash ? (int)(slash - base + 1) : 0, base, href);
    char *h = strchr(full, '#'); if (h) *h = 0;
    char *w = full;
    for (char *r = full; *r;) {                         /* percent-decode */
        if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) {
            char hex[3] = {r[1], r[2], 0}; *w++ = strtol(hex, NULL, 16); r += 3;
        } else *w++ = *r++;
    }
    *w = 0;
    char *parts[64]; int n = 0;
    for (char *t = strtok(full, "/"); t && n < 64; t = strtok(NULL, "/")) {
        if (!strcmp(t, "..")) { if (n) n--; }
        else if (strcmp(t, ".")) parts[n++] = t;
    }
    Str out = {0}; str_add(&out, "", 0);
    for (int i = 0; i < n; i++) { if (i) str_add(&out, "/", 1); str_add(&out, parts[i], strlen(parts[i])); }
    return out.d;
}

typedef struct { char *id, *href, *type, *props; } Item;
typedef struct { char *file, *frag, *title; int parent, part; bool heads; } Toc;   /* parent: index, -1 at the top */
typedef VEC(Toc) TocList;

#define TOC_DEEP 16
static void toc_add(TocList *t, const char *base, const char *href, const char *title, int parent) {
    const char *h = href ? strchr(href, '#') : NULL;
    Toc e = {href ? resolve(base, href) : xstrdup(""), xstrdup(h ? h + 1 : ""), xstrdup(title), parent, 0, false};
    PUSH(*t, e);
    if (parent >= 0) t->d[parent].heads = true;
}
/* The nearest heading above the entry being read. */
static int above(const int *at, int depth) {
    for (int d = (depth > TOC_DEEP ? TOC_DEEP : depth) - 2; d >= 0; d--) if (at[d] >= 0) return at[d];
    return -1;
}
static char *trimmed(Str *s) {
    while (s->n && s->d[s->n - 1] == ' ') s->d[--s->n] = 0;
    char *p = s->d ? s->d : "";
    while (*p == ' ') p++;
    return p;
}
static void read_ncx(TocList *toc, const char *name, const char *xml) {
    Xml x = {.p = xml}; Str text = {0}; char *label = NULL;
    bool in_text = false;
    int at[TOC_DEEP], depth = 0;                 /* the entry open at each level */
    while (xml_next(&x, in_text ? &text : NULL)) {
        if (!strcmp(x.name, "navPoint")) {
            if (x.close) { if (depth) depth--; }
            else if (!x.selfclose) { if (depth < TOC_DEEP) at[depth] = -1; depth++; }
        } else if (!strcmp(x.name, "text")) {
            if (x.close) { Str d = {0}; str_add(&d, "", 0); decode(&d, text.d ? text.d : "", text.n); free(label); label = xstrdup(trimmed(&d)); free(d.d); }
            in_text = !x.close; text.n = 0;
        } else if (!strcmp(x.name, "content") && label) {
            char *src = attr(&x, "src");
            if (src) {
                toc_add(toc, name, src, label, above(at, depth));
                if (depth && depth <= TOC_DEEP) at[depth - 1] = toc->n - 1;
            }
            free(src); free(label); label = NULL;
        }
    }
    free(text.d); free(label);
}
static void read_nav(TocList *toc, const char *name, const char *xml) {
    Xml x = {.p = xml}; Str text = {0}; char *href = NULL; int in_nav = 0, reading = 0;
    int at[TOC_DEEP], depth = 0;                 /* the entry open at each level of the lists */
    while (xml_next(&x, reading ? &text : NULL)) {
        if (!strcmp(x.name, "nav")) {
            char *type = attr(&x, "epub:type");
            if (!x.close) in_nav = type && strstr(type, "toc"); else in_nav = 0;
            free(type);
        } else if (in_nav && !strcmp(x.name, "li")) {
            if (x.close) { if (depth) depth--; }
            else if (!x.selfclose) { if (depth < TOC_DEEP) at[depth] = -1; depth++; }
        } else if (in_nav && (!strcmp(x.name, "a") || !strcmp(x.name, "span"))) {
            bool link = x.name[0] == 'a';
            if (!x.close && !x.selfclose) {
                if (link) { free(href); href = attr(&x, "href"); reading = 1; text.n = 0; }
                else if (!reading && depth && depth <= TOC_DEEP && at[depth - 1] < 0) { reading = 2; text.n = 0; }
            } else if (x.close && reading == (link ? 1 : 2)) {   /* a span alone is a heading with no page of its own */
                Str d = {0}; str_add(&d, "", 0); decode(&d, text.d ? text.d : "", text.n);
                if (!link || href) {
                    toc_add(toc, name, link ? href : NULL, trimmed(&d), above(at, depth));
                    if (depth && depth <= TOC_DEEP) at[depth - 1] = toc->n - 1;
                }
                free(d.d); free(href); href = NULL; reading = 0;
            }
        }
    }
    free(text.d); free(href);
}

/* ---- XHTML to paragraphs ---- */
typedef struct {
    Book *b; Str para, heading, sub; Chapter ch; int italic, in_heading, skip;
    char kind;                   /* 0, PARA_HEAD or PARA_QUOTE for the paragraph being read */
    bool at_start;               /* the next chapter pushed is where the book's text begins */
    bool caption;                /* the paragraph being read is a picture's caption */
    Zip *z;
    const char *cover;           /* the cover's name, which is not an illustration */
} Build;

static bool is_block(const char *n) {
    static const char *b[] = {"p", "div", "li", "blockquote", "br", "tr", "section", "h1", "h2", "h3", "h4", "h5", "h6", "body"};
    for (size_t i = 0; i < sizeof b / sizeof *b; i++) if (!strcmp(n, b[i])) return true;
    return false;
}
static void end_para(Build *s) {
    if (s->caption) {                              /* a caption joins the picture just before it */
        char *t = trimmed(&s->para), **last = s->ch.paras.n ? &s->ch.paras.d[s->ch.paras.n - 1] : NULL;
        if (*t && last && **last == PARA_IMAGE && !(*last)[1]) {
            Str k = {0}; str_add(&k, *last, 1); str_add(&k, t, strlen(t));
            free(*last); *last = k.d;
            s->para.n = 0; s->para.d[0] = 0; s->kind = 0;
        }
        s->caption = false;
    }
    char *p = trimmed(&s->para);
    bool visible = false;
    for (char *q = p; *q; q++) if ((unsigned char)*q > 2 && *q != ' ') visible = true;
    if (visible) {
        Str k = {0};
        if (s->kind) str_add(&k, &s->kind, 1);
        str_add(&k, p, strlen(p));
        PUSH(s->ch.paras, k.d);
    }
    s->kind = 0;
    s->para.n = 0; if (s->para.d) s->para.d[0] = 0;
    if (s->italic) str_add(&s->para, "\x01", 1);
}
/* The words of a heading, lower case, with "chapter" and its like left out, one space after each. */
static void bare_words(const char *t, char *out, size_t max) {
    size_t n = 0, start = 0;
    for (;; t++) {
        unsigned char c = *t;
        if (isalnum(c) || (c >= 0x80 && c != 0xC2 && c != 0xE2)) { if (n + 2 < max) out[n++] = tolower(c); continue; }
        if (c == 0xE2 && t[1] && t[2]) t += 2;                    /* curly quotes and dashes */
        else if (c == 0xC2 && t[1]) t++;
        else if (c && c < 0x20) continue;                         /* italics */
        if (n > start) {
            out[n] = 0;
            if (!strcmp(out + start, "chapter") || !strcmp(out + start, "chap")) n = start;
            else { out[n++] = ' '; start = n; }
        }
        if (!c) break;
    }
    out[n] = 0;
}
/* We draw a chapter's title ourselves, so a copy of it set as ordinary text at its head goes. */
static void drop_echo(Chapter *ch) {
    char title[300], said[300];
    bare_words(ch->title, title, sizeof title);
    int drop = 0;
    bool matched[300] = {false};
    while (drop < ch->paras.n && drop < 3) {
        const char *p = ch->paras.d[drop];
        if (*p == PARA_IMAGE || strchr(p, NOTE_OPEN) || strlen(p) > 160) break;
        bare_words(p, said, sizeof said);
        size_t l = strlen(said);
        const char *at = title;
        /* whole words of the title, not yet accounted for; an empty rest is the word "Chapter" alone */
        while (l && (at = strstr(at, said)) && ((at > title && at[-1] != ' ') || matched[at - title])) at++;
        if (l && !at) break;
        if (l) memset(matched + (at - title), true, l);
        drop++;
    }
    if (!drop || !*title) return;
    for (int i = 0; i < drop; i++) free(ch->paras.d[i]);
    memmove(ch->paras.d, ch->paras.d + drop, (size_t)(ch->paras.n - drop) * sizeof *ch->paras.d);
    ch->paras.n -= drop;
    for (int i = 0; i < ch->pics.n; i++) ch->pics.d[i].para -= drop;
}
/* A chapter past this is taken in pieces, so that no page ever needs the whole of it laid out. */
#define CHAPTER_MOST 400000
static void push_chapter(Book *b, Chapter *all) {
    int para = 0, note = 0, pic = 0;
    do {
        Chapter c = {.title = xstrdup(all->title), .part = all->part, .opens = all->opens && !para, .cont = para > 0};
        size_t held = 0;
        int from = para;
        for (; para < all->paras.n && (para == from || held < CHAPTER_MOST); para++) {
            const char *p = all->paras.d[para];
            held += strlen(p);
            for (const char *q = p; *q; q++) if (*q == NOTE_OPEN && note < all->notes.n) { PUSH(c.notes, all->notes.d[note]); note++; }
            for (; pic < all->pics.n && all->pics.d[pic].para == para; pic++) {
                Picture moved = all->pics.d[pic];
                moved.para -= from;
                PUSH(c.pics, moved);
            }
            PUSH(c.paras, all->paras.d[para]);
        }
        PUSH(b->chapters, c);
    } while (para < all->paras.n);
    free(all->title); free(all->paras.d); free(all->notes.d); free(all->pics.d);
}
static void end_chapter(Build *s) {
    end_para(s);
    if (s->ch.paras.n) {
        if (!s->ch.title) s->ch.title = xstrdup(trimmed(&s->heading));
        drop_echo(&s->ch);
        if (s->at_start) { s->b->start = s->b->chapters.n; s->at_start = false; }
        push_chapter(s->b, &s->ch);
    } else { free(s->ch.title); free(s->ch.paras.d); free(s->ch.pics.d); free(s->ch.notes.d); }
    memset(&s->ch, 0, sizeof s->ch);
    s->heading.n = 0; if (s->heading.d) s->heading.d[0] = 0;
}
/* Publishers often set subheadings and epigraphs as paragraphs with a telling class. */
static char kind_of(const char *class) {
    if (!class) return 0;
    if (strstr(class, "Epigraph") || strstr(class, "epigraph")) return PARA_QUOTE;
    if (strstr(class, "Sidebar-") || strstr(class, "Space-Break-Orn")) return PARA_QUOTE;
    if ((strstr(class, "Head") && !strstr(class, "Run-In")) || strstr(class, "subhead")) return PARA_HEAD;
    return 0;
}
/* A heading after the chapter has begun is a subheading, and belongs in the text. */
static void end_sub(Build *s) {
    char *t = trimmed(&s->sub);
    if (*t) {
        Str k = {0}; char h = PARA_HEAD;
        str_add(&k, &h, 1); str_add(&k, t, strlen(t));
        PUSH(s->ch.paras, k.d);
    }
    s->sub.n = 0; if (s->sub.d) s->sub.d[0] = 0;
}
/* The index of a heading in Book.parts, plus one. */
static int part_of(Book *b, TocList *toc, int i) {
    if (!toc->d[i].part) { PUSH(b->parts, xstrdup(toc->d[i].title)); toc->d[i].part = b->parts.n; }
    return toc->d[i].part;
}
static void begin_chapter(Build *s, TocList *toc, int i) {
    end_chapter(s);
    s->ch.title = xstrdup(toc->d[i].title);
    s->ch.opens = toc->d[i].heads;
    int h = toc->d[i].heads ? i : toc->d[i].parent;
    s->ch.part = h < 0 ? 0 : part_of(s->b, toc, h);
}
/* ---- footnotes ---- */
typedef struct {
    int file, at, end;           /* the link in its file: from its < to past </a> */
    int to, from, till;          /* the note's file and extent */
    bool hide;                   /* the note is taken out of the running text */
    char *id, *href, *mark;
    Note note;
} Ref;
typedef VEC(Ref) Refs;
typedef VEC(char *) Names;

/* "[12]" -> "12"; NULL if this is not the look of a note's mark. */
static char *mark_of(const char *t, bool *bracketed) {
    while (*t == ' ') t++;
    int n = strlen(t);
    while (n && t[n - 1] == ' ') n--;
    *bracketed = n > 2 && ((t[0] == '[' && t[n - 1] == ']') || (t[0] == '(' && t[n - 1] == ')') || (t[0] == '{' && t[n - 1] == '}'));
    if (*bracketed) t++, n -= 2;
    if (n < 1 || n > 9) return NULL;
    bool digits = true, symbols = true, roman = n <= 6, letter = n == 1 && isalpha((unsigned char)*t);
    for (int i = 0; i < n;) {
        unsigned char c = t[i];
        if (!isdigit(c)) digits = false;
        if (!strchr("ivxl", c)) roman = false;
        if (c == '*') i++;
        else if (c == 0xC2 && ((unsigned char)t[i + 1] == 0xA7 || (unsigned char)t[i + 1] == 0xB6)) i += 2;
        else if (c == 0xE2 && (unsigned char)t[i + 1] == 0x80 && ((unsigned char)t[i + 2] == 0xA0 || (unsigned char)t[i + 2] == 0xA1)) i += 3;
        else symbols = false, i++;
    }
    return (digits && n <= 4) || symbols || roman || letter ? xstrndup(t, n) : NULL;
}
static bool noteish(const char *s) {
    static const char *w[] = {"fn", "note", "ftn", "_edn", "foot"};
    for (int i = 0; s && i < 5; i++) if (strcasestr(s, w[i])) return true;
    return false;
}
/* The links in a file that call for a note. A link that opens its block is the way back, not there. */
static void find_refs(Refs *refs, const char *name, int file, const char *xml) {
    const char *body = strstr(xml, "<body");
    Xml x = {.p = body ? body : xml};
    Str text = {0};
    bool said = false;                              /* has the block said anything yet */
    int sup = 0;
    for (;;) {
        text.n = 0;
        int more = xml_next(&x, &text);
        for (int i = 0; i < text.n; i++) if (!isspace((unsigned char)text.d[i]) && !strchr("[(", text.d[i])) said = true;
        if (!more) break;
        if (is_block(x.name)) said = false;
        else if (!strcmp(x.name, "sup") && !x.selfclose) sup += x.close ? -1 : 1;
        if (strcmp(x.name, "a") || x.close || x.selfclose) continue;
        char *href = attr(&x, "href"), *type = attr(&x, "epub:type"), *role = attr(&x, "role"), *cls = attr(&x, "class");
        const char *hash = href ? strchr(href, '#') : NULL;
        if (hash && hash[1] && !strstr(href, "://")) {
            bool declared = (type && strstr(type, "noteref")) || (role && strstr(role, "noteref"));
            int at = (int)(x.at - xml), inner_sup = 0;
            Str in = {0}, t = {0}; str_add(&in, "", 0); str_add(&t, "", 0);
            Xml y = x;
            while (xml_next(&y, &in)) {
                if (!strcmp(y.name, "sup")) inner_sup = 1;
                if (!strcmp(y.name, "a") && y.close) break;
            }
            decode(&t, in.d, in.n);
            bool bracketed;
            char *mark = mark_of(t.d, &bracketed);
            if (mark && (declared || (said && (sup > 0 || inner_sup || bracketed || !isalnum((unsigned char)*mark)
                                               || noteish(hash + 1) || noteish(cls))))) {
                Ref r = {.file = file, .at = at, .end = (int)(y.p - xml), .to = -1,
                         .id = xstrdup(hash + 1), .href = hash == href ? xstrdup(name) : resolve(name, href), .mark = mark};
                PUSH(*refs, r);
                said = true;
                x.p = y.p;
            } else free(mark);
            free(in.d); free(t.d);
        }
        free(href); free(type); free(role); free(cls);
    }
    free(text.d);
}
static bool holds_note(const char *n) {
    return !strcmp(n, "p") || !strcmp(n, "div") || !strcmp(n, "li") || !strcmp(n, "aside") || !strcmp(n, "section")
        || !strcmp(n, "blockquote") || !strcmp(n, "dd");
}
/* The paragraphs of the note between from and till, without the link back and its number. */
static void read_note(Note *note, const char *xml, int from, int till, const char *mark) {
    Xml x = {.p = xml + from};
    Str raw = {0}, para = {0};
    str_add(&para, "", 0);
    int italic = 0;
    for (;;) {
        raw.n = 0;
        int more = xml_next(&x, &raw);
        bool past = !more || x.at - xml >= till;
        int n = raw.n;
        if (raw.n && raw.d + 0) {
            /* the last stretch may run on past the note's end */
            const char *end = more ? x.at : x.p;
            if (end - xml > till) n -= (int)(end - xml) - till;
        }
        if (n > 0) decode(&para, raw.d, n);
        if (!past && !strcmp(x.name, "a") && !x.close && !x.selfclose && !para.d[strspn(para.d, " [(")]) {
            Str in = {0}, t = {0}; str_add(&in, "", 0); str_add(&t, "", 0);
            Xml y = x;
            while (xml_next(&y, &in)) if (!strcmp(y.name, "a") && y.close) break;
            decode(&t, in.d, in.n);
            bool b;
            char *m = mark_of(t.d, &b);
            if (m) x.p = y.p;                        /* the way back */
            free(m); free(in.d); free(t.d);
            continue;
        }
        if (!past && (!strcmp(x.name, "i") || !strcmp(x.name, "em") || !strcmp(x.name, "cite"))) {
            if (!x.close && !x.selfclose && !italic++) str_add(&para, "\x01", 1);
            else if (x.close && italic && !--italic) str_add(&para, "\x02", 1);
        }
        if (past || is_block(x.name)) {
            char *t = trimmed(&para);
            if (!note->paras.n) {                    /* "12. " or "[12] " at its head says nothing new */
                char *q = t;
                while (*q == 1 || *q == ' ' || *q == '[' || *q == '(') q++;
                size_t l = strlen(mark);
                if (!strncmp(q, mark, l) && (!isalnum((unsigned char)q[l]) || !isdigit((unsigned char)*mark))) {
                    q += l;
                    while (*q && strchr(" .:)]", *q)) q++;
                    bool was_italic = *t == 1;
                    memmove(t + was_italic, q, strlen(q) + 1);
                }
            }
            bool visible = false;
            for (char *q = t; *q; q++) if ((unsigned char)*q > PARA_MARKS && *q != ' ' && !strchr("[]().", *q)) visible = true;
            if (visible) PUSH(note->paras, xstrdup(t));
            para.n = 0; para.d[0] = 0;
            if (italic) str_add(&para, "\x01", 1);
        }
        if (past) break;
    }
    free(raw.d); free(para.d);
}
/* Where a reference's note is, and what it says. */
static void find_note(Ref *r, const char *xml) {
    const char *body = strstr(xml, "<body");
    Xml x = {.p = body ? body : xml};
    int block = -1;
    char bname[32] = "";
    bool apart = false;
    while (xml_next(&x, NULL)) {
        if (x.close) continue;
        if (holds_note(x.name)) { block = (int)(x.at - xml); memcpy(bname, x.name, 32); }
        char *id = attr(&x, "id");
        if (!id) id = attr(&x, "name");
        bool it = id && !strcmp(id, r->id);
        free(id);
        if (!it) continue;
        if (block < 0) return;
        char *type = attr(&x, "epub:type");
        apart = type && (strstr(type, "footnote") || strstr(type, "rearnote") || strstr(type, "endnote"));
        free(type);
        /* to the end of the block; if it holds nothing but the anchor, on to the next */
        Xml y = {.p = xml + block};
        int depth = 0, tries = 0;
        while (xml_next(&y, NULL)) {
            if (y.name[0] == 'h' && isdigit((unsigned char)y.name[1])) return;     /* a chapter, not a note */
            if (strcmp(y.name, bname) || y.selfclose) continue;
            depth += y.close ? -1 : 1;
            if (depth) continue;
            int till = (int)(y.p - xml);
            if (till - block > 20000) return;
            read_note(&r->note, xml, block, till, r->mark);
            if (r->note.paras.n || tries++) { r->from = block; r->till = till; break; }
            while (xml_next(&y, NULL) && (y.close || !holds_note(y.name))) {}
            if (!y.name[0] || y.close) return;
            memcpy(bname, y.name, 32);
            y.p = y.at;
        }
        r->hide = apart;
        return;
    }
}
/* Every note the book calls for, read before the text is. */
static void gather_notes(Zip *z, const Names *files, Refs *refs) {
    for (int i = 0; i < files->n; i++) {
        char *data = zip_read(z, files->d[i], NULL);
        if (data) find_refs(refs, files->d[i], i, data);
        free(data);
    }
    char *data = NULL, *open = NULL;
    for (int k = 0; k < refs->n; k++) {
        Ref *r = &refs->d[k];
        if (!open || strcmp(open, r->href)) {
            free(data); free(open);
            open = xstrdup(r->href);
            data = zip_read(z, open, NULL);
        }
        for (int i = 0; i < files->n; i++) if (!strcmp(files->d[i], r->href)) r->to = i;
        if (data) find_note(r, data);
        if (!r->note.paras.n) continue;
        if (r->to == r->file) {
            r->hide = true;
            /* a "note" holding its own mark is no note at all */
            if (r->at >= r->from && r->at < r->till) {
                for (int i = 0; i < r->note.paras.n; i++) free(r->note.paras.d[i]);
                free(r->note.paras.d);
                memset(&r->note, 0, sizeof r->note);
                r->hide = false;
            }
        }
    }
    free(data); free(open);
}

/* ---- pictures ---- */
static void add_picture(Build *s, const char *file, const char *src) {
    if (!src || strstr(src, "://") || !strncmp(src, "data:", 5)) return;
    char *name = resolve(file, src), *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    size_t len;
    char *data = strcasestr(base, "cover") || (s->cover && !strcmp(s->cover, name)) ? NULL : zip_read(s->z, name, &len);
    int w, h;
    /* ornaments, rules and publishers' marks are smaller than this */
    if (data && image_size(data, len, &w, &h) && w >= 120 && h >= 100) {
        end_para(s);
        char mark[2] = {PARA_IMAGE, 0};
        Picture p = {name, w, h, s->ch.paras.n};
        PUSH(s->ch.pics, p);
        PUSH(s->ch.paras, xstrdup(mark));
        name = NULL;
    }
    free(data); free(name);
}

static void read_xhtml(Build *s, const char *file, int number, const char *xml, TocList *toc, const Refs *refs) {
    const char *body = strstr(xml, "<body");
    Xml x = {.p = body ? body : xml};
    /* a contents entry without a fragment starts a chapter at the top of its file */
    for (int i = 0; i < toc->n; i++)
        if (!strcmp(toc->d[i].file, file) && !toc->d[i].frag[0]) {
            begin_chapter(s, toc, i); break;
        }
    Str raw = {0};
    for (;;) {
        raw.n = 0;
        int more = xml_next(&x, &raw);
        if (!s->skip && raw.n) decode(s->in_heading == 1 ? &s->heading : s->in_heading == 2 ? &s->sub : &s->para, raw.d, raw.n);
        if (!more) break;
        const char *n = x.name;
        int at = (int)(x.at - xml);
        const Ref *mark = NULL;
        bool hidden = false;
        for (int i = 0; i < refs->n; i++) {
            const Ref *r = &refs->d[i];
            if (!r->note.paras.n) continue;
            if (r->hide && r->to == number && r->from == at) { x.p = xml + r->till; hidden = true; break; }
            if (r->file == number && r->at == at) mark = r;
        }
        if (hidden) continue;
        if (mark && !s->skip && !s->in_heading) {
            Note copy = {xstrdup(mark->mark), {0}};
            for (int i = 0; i < mark->note.paras.n; i++) PUSH(copy.paras, xstrdup(mark->note.paras.d[i]));
            PUSH(s->ch.notes, copy);
            while (s->para.n && s->para.d[s->para.n - 1] == ' ') s->para.d[--s->para.n] = 0;   /* it hugs its word */
            char o = NOTE_OPEN, c = NOTE_CLOSE;
            str_add(&s->para, &o, 1); str_add(&s->para, mark->mark, strlen(mark->mark)); str_add(&s->para, &c, 1);
            x.p = xml + mark->end;
            continue;
        }
        if ((!strcmp(n, "img") || !strcmp(n, "image")) && !x.close && !s->skip && !s->in_heading) {
            char *src = attr(&x, !strcmp(n, "img") ? "src" : "xlink:href");
            if (!src && !strcmp(n, "image")) src = attr(&x, "href");
            add_picture(s, file, src);
            free(src);
            continue;
        }
        if (!strcmp(n, "figcaption")) {
            end_para(s);
            if (!x.close) s->caption = true;
            continue;
        }
        if (!strcmp(n, "script") || !strcmp(n, "style") || !strcmp(n, "table")) {
            if (!x.selfclose) s->skip += x.close ? -1 : 1;
            continue;
        }
        if (!x.close) {
            char *id = attr(&x, "id");
            for (int i = 0; id && i < toc->n; i++)
                if (toc->d[i].frag[0] && !strcmp(toc->d[i].frag, id) && !strcmp(toc->d[i].file, file)) {
                    begin_chapter(s, toc, i); break;
                }
            free(id);
        }
        if (n[0] == 'h' && n[1] >= '1' && n[1] <= '6' && !n[2]) {
            /* headings are drawn by us as the chapter opening, so keep them out of the text */
            end_para(s);
            if (x.close || x.selfclose) {
                if (s->in_heading == 2) end_sub(s);
                s->in_heading = 0;
            } else {
                s->in_heading = s->ch.paras.n ? 2 : 1;
                if (s->in_heading == 1 && s->heading.n) str_add(&s->heading, " ", 1);
            }
        } else if (!strcmp(n, "i") || !strcmp(n, "em") || !strcmp(n, "cite")) {
            if (x.selfclose) continue;
            if (!x.close) { if (!s->italic++) str_add(&s->para, "\x01", 1); }
            else if (s->italic && !--s->italic) str_add(&s->para, "\x02", 1);
        } else if (is_block(n)) {
            if (s->in_heading) str_add(s->in_heading == 1 ? &s->heading : &s->sub, " ", 1);
            else {
                end_para(s);
                if (!x.close && !x.selfclose && strcmp(n, "br")) {
                    char *class = attr(&x, "class");
                    s->kind = kind_of(class);
                    if (class && strcasestr(class, "caption")) s->caption = true;
                    free(class);
                }
            }
        }
    }
    free(raw.d);
    end_para(s);
}

Book *epub_open(const char *path, bool metadata_only) {
    Zip *z = zip_open(path);
    if (!z) return NULL;
    Book *b = NULL;
    char *container = zip_read(z, "META-INF/container.xml", NULL), *opfname = NULL, *opf = NULL;
    VEC(Item) items = {0}; VEC(char *) spine = {0}; TocList toc = {0};
    if (container) {
        Xml x = {.p = container};
        while (xml_next(&x, NULL)) if (!strcmp(x.name, "rootfile")) { opfname = attr(&x, "full-path"); break; }
    }
    if (opfname) opf = zip_read(z, opfname, NULL);
    if (!opf) goto out;
    b = xcalloc(sizeof *b);
    Xml x = {.p = opf}; Str text = {0}; char **want = NULL; char *start = NULL;
    while (xml_next(&x, want ? &text : NULL)) {
        if (want && x.close) {
            Str d = {0}; str_add(&d, "", 0); decode(&d, text.d ? text.d : "", text.n);
            *want = xstrdup(trimmed(&d)); free(d.d); want = NULL;
        }
        text.n = 0;
        if (x.close) continue;
        if (!strcmp(x.name, "title") && !b->title) want = &b->title;
        else if (!strcmp(x.name, "creator") && !b->author) want = &b->author;
        else if (!strcmp(x.name, "language") && !b->lang) want = &b->lang;
        else if (!strcmp(x.name, "reference")) {          /* the guide says where the text starts */
            char *type = attr(&x, "type"), *href = attr(&x, "href");
            if (type && href && !strcmp(type, "text") && !start) start = resolve(opfname, href);
            free(type); free(href);
        }
        else if (!strcmp(x.name, "item")) {
            Item it = {attr(&x, "id"), attr(&x, "href"), attr(&x, "media-type"), attr(&x, "properties")};
            PUSH(items, it);
        } else if (!strcmp(x.name, "itemref")) {
            char *id = attr(&x, "idref");
            if (id) PUSH(spine, id);
        }
    }
    free(text.d);
    if (!b->title || !*b->title) {
        const char *s = strrchr(path, '/'); s = s ? s + 1 : path;
        free(b->title); b->title = xstrndup(s, strcspn(s, "."));
    }
    if (!b->author) b->author = xstrdup("Unknown");
    if (metadata_only) goto out;

    for (int i = 0; i < items.n && !toc.n; i++)
        if (items.d[i].href && items.d[i].props && strstr(items.d[i].props, "nav")) {
            char *name = resolve(opfname, items.d[i].href), *data = zip_read(z, name, NULL);
            if (data) read_nav(&toc, name, data);
            free(data); free(name);
        }
    for (int i = 0; i < items.n && !toc.n; i++)
        if (items.d[i].href && items.d[i].type && strstr(items.d[i].type, "ncx")) {
            char *name = resolve(opfname, items.d[i].href), *data = zip_read(z, name, NULL);
            if (data) read_ncx(&toc, name, data);
            free(data); free(name);
        }
    Build s = {.b = b, .z = z};
    Names files = {0};
    Refs refs = {0};
    char *cover = NULL;
    for (int i = 0; i < items.n; i++)
        if (items.d[i].href && items.d[i].props && strstr(items.d[i].props, "cover-image")) {
            cover = resolve(opfname, items.d[i].href);
            break;
        }
    s.cover = cover;
    for (int k = 0; k < spine.n; k++)
        for (int i = 0; i < items.n; i++) {
            if (!items.d[i].id || !items.d[i].href || strcmp(items.d[i].id, spine.d[k])) continue;
            if (!items.d[i].props || !strstr(items.d[i].props, "nav")) PUSH(files, resolve(opfname, items.d[i].href));
            break;
        }
    gather_notes(z, &files, &refs);
    for (int k = 0; k < spine.n; k++)
        for (int i = 0; i < items.n; i++) {
            if (!items.d[i].id || !items.d[i].href || strcmp(items.d[i].id, spine.d[k])) continue;
            if (items.d[i].props && strstr(items.d[i].props, "nav")) break;
            char *name = resolve(opfname, items.d[i].href), *data = zip_read(z, name, NULL);
            /* without a contents list, each file is a chapter */
            if (!toc.n) end_chapter(&s);
            if (start && !strcmp(start, name)) { end_chapter(&s); s.at_start = true; }
            int number = -1;
            for (int f = 0; f < files.n && number < 0; f++) if (!strcmp(files.d[f], name)) number = f;
            if (data) read_xhtml(&s, name, number, data, &toc, &refs);
            free(data); free(name);
            break;
        }
    end_chapter(&s);
    free(s.para.d); free(s.heading.d); free(s.sub.d);
    for (int i = 0; i < refs.n; i++) {
        Ref *r = &refs.d[i];
        for (int k = 0; k < r->note.paras.n; k++) free(r->note.paras.d[k]);
        free(r->note.paras.d); free(r->id); free(r->href); free(r->mark);
    }
    for (int i = 0; i < files.n; i++) free(files.d[i]);
    free(refs.d); free(files.d); free(cover);
    /* no guide: look for the usual first chapter */
    for (int i = 0; i < b->chapters.n; i++) {
        const char *t = b->chapters.d[i].title;
        if (!strncasecmp(t, "introduction", 12) || !strncasecmp(t, "prologue", 8) || !strncmp(t, "1. ", 3)
            || (!strncasecmp(t, "chapter 1", 9) && !isdigit((unsigned char)t[9]))) {
            b->start = i;
            break;                                            /* the first such, even if it is chapter 0 */
        }
    }
    free(start);
out:
    for (int i = 0; i < items.n; i++) { free(items.d[i].id); free(items.d[i].href); free(items.d[i].type); free(items.d[i].props); }
    for (int i = 0; i < spine.n; i++) free(spine.d[i]);
    for (int i = 0; i < toc.n; i++) { free(toc.d[i].file); free(toc.d[i].frag); free(toc.d[i].title); }
    free(items.d); free(spine.d); free(toc.d); free(opf); free(opfname); free(container);
    zip_close(z);
    return b;
}
void epub_free(Book *b) {
    if (!b) return;
    for (int i = 0; i < b->chapters.n; i++) {
        Chapter *c = &b->chapters.d[i];
        for (int j = 0; j < c->pics.n; j++) free(c->pics.d[j].name);
        for (int j = 0; j < c->notes.n; j++) {
            for (int k = 0; k < c->notes.d[j].paras.n; k++) free(c->notes.d[j].paras.d[k]);
            free(c->notes.d[j].paras.d); free(c->notes.d[j].mark);
        }
        free(c->pics.d); free(c->notes.d);
        for (int j = 0; j < b->chapters.d[i].paras.n; j++) free(b->chapters.d[i].paras.d[j]);
        free(b->chapters.d[i].paras.d); free(b->chapters.d[i].title);
    }
    free(b->chapters.d); for (int i = 0; i < b->parts.n; i++) free(b->parts.d[i]);
    free(b->parts.d);
    free(b->title); free(b->author); free(b->lang); free(b);
}
