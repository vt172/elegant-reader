/* Justified, hyphenated line breaking and pagination. */
#include "layout.h"
#include "hyph.h"

typedef struct { int para, start, len; bool italic, space; float w; } Tok;
typedef VEC(Tok) Toks;

/* Books repeat their words, so shaped widths are remembered. */
static float measure(const Style *st, const char *s, int len, bool italic) {
    static struct { char word[22]; uint8_t len, italic; uint16_t px; float w; } cache[1 << 14];
    if (len <= 0 || len > 22) return text_width(italic ? F_ITALIC : F_REGULAR, st->px, s, len, 0);
    uint32_t h = 2166136261u ^ italic ^ (uint32_t)st->px << 1;
    for (int i = 0; i < len; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    h &= (1 << 14) - 1;
    if (cache[h].len == len && cache[h].italic == italic && cache[h].px == st->px && !memcmp(cache[h].word, s, len))
        return cache[h].w;
    memcpy(cache[h].word, s, len);
    cache[h].len = len; cache[h].italic = italic; cache[h].px = st->px;
    return cache[h].w = text_width(italic ? F_ITALIC : F_REGULAR, st->px, s, len, 0);
}
/* Splits a paragraph at spaces, italic switches and dashes (a line may break after a dash). */
static void tokenize(const Style *st, const char *p, int para, int from, Toks *t) {
    bool italic = false, space = false;
    int i = 0, start = -1;
    for (;;) {
        unsigned char c = p[i];
        bool stop = !c || c == ' ' || c <= PARA_QUOTE;
        if (stop && start >= 0) {
            if (start >= from) {
                Tok k = {para, start, i - start, italic, space, measure(st, p + start, i - start, italic)};
                PUSH(*t, k); space = false;
            }
            start = -1;
        }
        if (!c) break;
        if (c == ' ') space = true;
        else if (c == 1) italic = true;
        else if (c == 2) italic = false;
        else if (c <= PARA_QUOTE) {}
        else {
            if (start < 0) start = i;
            uint32_t cp; int n = utf8_next(p + i, &cp);
            i += n;
            if ((cp == 0x2014 || (cp == '-' && i - start > 2)) && p[i] && p[i] != ' ' && start >= from) {
                Tok k = {para, start, i - start, italic, space, measure(st, p + start, i - start, italic)};
                PUSH(*t, k); space = false; start = -1;
            }
            continue;
        }
        i++;
    }
}

/* Longest hyphenated head of tok that fits in room; returns bytes, 0 if none. */
static int split(const Style *st, const char *p, const Tok *k, float room, float *w) {
    const char *s = p + k->start;
    int a = 0;
    while (a < k->len && !isalpha((unsigned char)s[a])) a++;
    int b = a;
    while (b < k->len && isalpha((unsigned char)s[b])) b++;
    if (b - a < 5 || b - a > 60) return 0;
    bool can[64];
    hyph_word(s + a, b - a, can);
    for (int i = b - a - 1; i > 0; i--) {
        if (!can[i]) continue;
        char tmp[256];
        if (a + i > 250) continue;
        memcpy(tmp, s, a + i); tmp[a + i] = '-';
        float width = measure(st, tmp, a + i + 1, k->italic);
        if (width <= room) { *w = width; return a + i; }
    }
    return 0;
}

static void emit(const Style *st, const char *p, Layout *l, Tok *row, int n, int avail, int x0,
                 bool last, bool hyphen, bool indented, bool centred) {
    Line line = {l->runs.n, n, indented};
    float used = 0; int gaps = 0;
    for (int i = 0; i < n; i++) {
        used += row[i].w;
        if (i && row[i].space) { gaps++; used += measure(st, " ", 1, false); }
    }
    float extra = (!last && gaps) ? (avail - used) / gaps : 0;
    float x = x0 + (centred ? (avail - used) / 2 : 0);
    (void)p;
    for (int i = 0; i < n; i++) {
        if (i && row[i].space) x += measure(st, " ", 1, false) + extra;
        Run r = {row[i].para, row[i].start, row[i].len, (int)(x + 0.5f), (int)(row[i].w + 0.5f),
                 row[i].italic, hyphen && i == n - 1};
        PUSH(l->runs, r);
        x += row[i].w;
    }
    PUSH(l->lines, line);
}

static void break_para(const Chapter *ch, int para, const Style *st, Layout *l) {
    const char *p = ch->paras.d[para];
    bool head = *p == PARA_HEAD, quote = *p == PARA_QUOTE;
    bool after_head = para > 0 && ch->paras.d[para - 1][0] == PARA_HEAD;
    if (head && l->lines.n) {                        /* room above a subheading */
        Line gap = {l->runs.n, 0, false};
        PUSH(l->lines, gap);
    }
    bool dropping = para == 0 && l->drop[0];
    int from = 0;
    if (dropping) {                                  /* skip the letters drawn as the capital */
        const char *at = strstr(p, l->drop + strlen(l->drop) - 1);
        uint32_t cp;
        int i = 0;
        while ((unsigned char)p[i] <= ' ' && p[i]) i++;
        i += utf8_next(p + i, &cp);
        if ((cp == 0x201C || cp == 0x2018 || cp == '"' || cp == '\'') && p[i]) i += utf8_next(p + i, &cp);
        from = i;
        (void)at;
    }
    Toks t = {0};
    tokenize(st, p, para, 0, &t);
    if (head || quote)                                /* both are set in italics */
        for (int k = 0; k < t.n; k++) {
            t.d[k].italic = true;
            t.d[k].w = measure(st, p + t.d[k].start, t.d[k].len, true);
        }
    if (dropping) {                                   /* trim the dropped letters off the first words */
        int w = 0;
        for (int i = 0; i < t.n; i++) {
            Tok k = t.d[i];
            if (k.start + k.len <= from) continue;
            if (k.start < from) {
                k.len -= from - k.start; k.start = from; k.space = false;
                k.w = measure(st, p + k.start, k.len, k.italic);
            }
            t.d[w++] = k;
        }
        t.n = w;
    }
    float space = measure(st, " ", 1, false);
    int i = 0, lineno = 0;
    VEC(Tok) row = {0};
    while (i < t.n) {
        bool beside = dropping && lineno < 3;
        bool indented = para > 0 && lineno == 0 && !head && !quote && !after_head;
        int x0 = beside ? l->drop_w : indented || quote ? st->indent : 0;
        int avail = st->width - x0 - (quote ? st->indent : 0);
        float used = 0; bool hyphen = false;
        row.n = 0;
        while (i < t.n) {
            Tok k = t.d[i];
            float gap = row.n && k.space ? space : 0;
            /* spaces may shrink by up to a fifth to take one more word */
            if (used + gap + k.w <= avail + 0.0f) { PUSH(row, k); used += gap + k.w; i++; continue; }
            float w;
            int cut = head ? 0 : split(st, p, &k, avail - used - gap, &w);
            if (cut) {
                Tok h = k; h.len = cut; h.w = w;
                PUSH(row, h); hyphen = true;
                t.d[i].start += cut; t.d[i].len -= cut; t.d[i].space = false;
                t.d[i].w = measure(st, p + t.d[i].start, t.d[i].len, k.italic);
            } else if (!row.n) { PUSH(row, k); i++; }  /* a word wider than the line */
            break;
        }
        emit(st, p, l, row.d, row.n, avail, x0, head || i >= t.n, hyphen, indented, head);
        lineno++;
    }
    free(row.d); free(t.d);
}

static void pick_drop(const Chapter *ch, const Style *st, Layout *l) {
    l->drop[0] = 0; l->drop_w = 0;
    if (!ch->paras.n || strlen(ch->paras.d[0]) < 120) return;   /* too short to wrap three lines */
    const char *p = ch->paras.d[0];
    if (*p == PARA_HEAD || *p == PARA_QUOTE) return;
    while (*p && (unsigned char)*p <= ' ') p++;
    uint32_t cp; int n = utf8_next(p, &cp);
    if (cp == 0x201C || cp == 0x2018 || cp == '"' || cp == '\'') p += n, n = utf8_next(p, &cp);
    if (!((cp < 128 && isalpha((int)cp)) || (cp >= 0xC0 && cp < 0x250))) return;
    memcpy(l->drop, p, n); l->drop[n] = 0;
    l->drop_w = (int)(text_width(F_REGULAR, st->drop_px, l->drop, n, 0) + st->px * 0.36f);
}

void layout_chapter(const Chapter *ch, const Style *st, Layout *l) {
    memset(l, 0, sizeof *l);
    pick_drop(ch, st, l);
    for (int i = 0; i < ch->paras.n; i++) break_para(ch, i, st, l);
    int at = 0;
    do {
        int room = l->pages.n ? st->lines : st->first_lines;
        Page pg = {at, l->lines.n - at < room ? l->lines.n - at : room, 0};
        for (int i = pg.first; i < pg.first + pg.count; i++) pg.words += l->lines.d[i].count;
        PUSH(l->pages, pg);
        at += pg.count;
    } while (at < l->lines.n);
    Page *last = &l->pages.d[l->pages.n - 1];
    int room = l->pages.n > 1 ? st->lines : st->first_lines;
    if (room - last->count < st->end_lines) {
        Page pg = {at, 0, 0};
        PUSH(l->pages, pg);
        l->end_on_own_page = true;
    }
}

void layout_free(Layout *l) {
    free(l->runs.d); free(l->lines.d); free(l->pages.d);
    memset(l, 0, sizeof *l);
}

int layout_find(const Layout *l, int para, int off) {
    int best = 0;
    for (int p = 0; p < l->pages.n; p++) {
        if (!l->pages.d[p].count) continue;
        Run r = l->runs.d[l->lines.d[l->pages.d[p].first].first];
        if (r.para < para || (r.para == para && r.start <= off)) best = p;
    }
    return best;
}
