/* Justified, hyphenated line breaking and pagination. */
#include "layout.h"
#include "hyph.h"

typedef struct { int para, start, len; bool italic, space; float w; int note; } Tok;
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
/* Splits a paragraph at spaces, italic switches and dashes (a line may break after a dash).
   A footnote's mark is a small word of its own, numbered from *note. */
static void tokenize(const Style *st, const char *p, int para, int from, Toks *t, int *note) {
    bool italic = false, space = false;
    int i = 0, start = -1;
    for (;;) {
        unsigned char c = p[i];
        bool stop = !c || c == ' ' || c <= PARA_MARKS;
        if (stop && start >= 0) {
            if (start >= from) {
                Tok k = {para, start, i - start, italic, space, measure(st, p + start, i - start, italic), -1};
                PUSH(*t, k); space = false;
            }
            start = -1;
        }
        if (!c) break;
        if (c == ' ') space = true;
        else if (c == 1) italic = true;
        else if (c == 2) italic = false;
        else if (c == NOTE_OPEN) {
            int a = ++i;
            while (p[i] && p[i] != NOTE_CLOSE) i++;
            Style small = *st; small.px = st->note_px;
            Tok k = {para, a, i - a, false, false, measure(&small, p + a, i - a, false) + 2, (*note)++};
            PUSH(*t, k);
            if (!p[i]) break;
        }
        else if (c <= PARA_MARKS) {}
        else {
            if (start < 0) start = i;
            uint32_t cp; int n = utf8_next(p + i, &cp);
            i += n;
            if ((cp == 0x2014 || (cp == '-' && i - start > 2)) && p[i] && p[i] != ' ' && start >= from) {
                Tok k = {para, start, i - start, italic, space, measure(st, p + start, i - start, italic), -1};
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
    Line line = {.first = l->runs.n, .count = n, .indented = indented, .h = st->line_h, .pic = -1, .para = n ? row[0].para : 0};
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
                 row[i].italic, hyphen && i == n - 1, row[i].note};
        PUSH(l->runs, r);
        x += row[i].w;
    }
    PUSH(l->lines, line);
}

static void break_para(const Chapter *ch, int para, const Style *st, Layout *l, int *note);
/* A picture, as wide as the column and no taller than a page, with its caption under it. */
static void place_picture(const Chapter *ch, int para, const Style *st, Layout *l, int *note) {
    int at = 0;
    while (at < ch->pics.n && ch->pics.d[at].para != para) at++;
    if (at == ch->pics.n) return;
    const Picture *pic = &ch->pics.d[at];
    Layout cap = {0};
    const char *text = ch->paras.d[para] + 1;
    if (*text) {                                  /* the caption, centred in small italics */
        Toks t = {0};
        Style small = *st; small.px = st->note_px; small.line_h = st->note_line_h;
        tokenize(&small, ch->paras.d[para], para, 0, &t, note);
        for (int k = 0; k < t.n; k++) {
            t.d[k].italic = true; t.d[k].note = -1;
            t.d[k].w = measure(&small, ch->paras.d[para] + t.d[k].start, t.d[k].len, true);
        }
        float space = measure(&small, " ", 1, false);
        for (int i = 0; i < t.n;) {
            float used = t.d[i].w;
            int j = i + 1;
            while (j < t.n && used + (t.d[j].space ? space : 0) + t.d[j].w <= st->width) used += (t.d[j].space ? space : 0) + t.d[j].w, j++;
            emit(&small, NULL, l, t.d + i, j - i, st->width, 0, true, false, false, true);
            l->lines.d[l->lines.n - 1].small = true;
            PUSH(cap.lines, l->lines.d[l->lines.n - 1]);
            l->lines.n--;
            i = j;
        }
        free(t.d);
    }
    int w = pic->w * 2 < st->width ? pic->w * 2 : st->width;
    int h = (int)((long)pic->h * w / pic->w), gap = st->line_h / 2;
    int room = st->first_lines * st->line_h - cap.lines.n * st->note_line_h - 2 * gap;
    if (h > room) { w = (int)((long)w * room / h); h = room; }
    Line line = {.first = l->runs.n, .h = h + 2 * gap, .pic = at, .para = para, .pic_w = w, .pic_h = h};
    PUSH(l->lines, line);
    for (int i = 0; i < cap.lines.n; i++) PUSH(l->lines, cap.lines.d[i]);
    if (cap.lines.n) l->lines.d[l->lines.n - 1].h += gap;
    free(cap.lines.d);
}
static void break_para(const Chapter *ch, int para, const Style *st, Layout *l, int *note) {
    const char *p = ch->paras.d[para];
    if (*p == PARA_IMAGE) { place_picture(ch, para, st, l, note); return; }
    bool head = *p == PARA_HEAD, quote = *p == PARA_QUOTE;
    bool after_head = para > 0 && ch->paras.d[para - 1][0] == PARA_HEAD;
    if (head && l->lines.n) {                        /* room above a subheading */
        Line gap = {.first = l->runs.n, .h = st->line_h, .pic = -1, .para = para};
        PUSH(l->lines, gap);
    }
    bool dropping = para == 0 && l->drop[0];
    int from = 0;
    if (dropping) {                                  /* skip the letters drawn as the capital */
        const char *at = strstr(p, l->drop + strlen(l->drop) - 1);
        uint32_t cp;
        int i = 0;
        while ((unsigned char)p[i] <= ' ' && p[i]) i++;          /* a mark never opens a chapter */
        i += utf8_next(p + i, &cp);
        if ((cp == 0x201C || cp == 0x2018 || cp == '"' || cp == '\'') && p[i]) i += utf8_next(p + i, &cp);
        from = i;
        (void)at;
    }
    Toks t = {0};
    tokenize(st, p, para, 0, &t, note);
    if (head || quote)                                /* both are set in italics */
        for (int k = 0; k < t.n; k++) {
            if (t.d[k].note >= 0) continue;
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
        bool after_pic = para > 0 && ch->paras.d[para - 1][0] == PARA_IMAGE;
        bool indented = para > 0 && lineno == 0 && !head && !quote && !after_head && !after_pic;
        int x0 = beside ? l->drop_w : indented || quote ? st->indent : !para && !lineno ? st->hang : 0;
        int avail = st->width - x0 - (quote ? st->indent : 0);
        float used = 0; bool hyphen = false;
        row.n = 0;
        while (i < t.n) {
            Tok k = t.d[i];
            float gap = row.n && k.space ? space : 0, tail = 0;
            /* a word takes its footnote marks with it */
            for (int m = i + 1; m < t.n && t.d[m].note >= 0; m++) tail += t.d[m].w;
            if (k.note >= 0 && row.n) { PUSH(row, k); used += k.w; i++; continue; }
            if (used + gap + k.w + tail <= avail + 0.0f) { PUSH(row, k); used += gap + k.w; i++; continue; }
            float w;
            int cut = head || k.note >= 0 ? 0 : split(st, p, &k, avail - used - gap, &w);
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
    if (*p == PARA_HEAD || *p == PARA_QUOTE || *p == PARA_IMAGE) return;
    while (*p && (unsigned char)*p <= ' ') p++;
    uint32_t cp; int n = utf8_next(p, &cp);
    if (cp == 0x201C || cp == 0x2018 || cp == '"' || cp == '\'') p += n, n = utf8_next(p, &cp);
    if (!((cp < 128 && isalpha((int)cp)) || (cp >= 0xC0 && cp < 0x250))) return;
    memcpy(l->drop, p, n); l->drop[n] = 0;
    l->drop_w = (int)(text_width(F_REGULAR, st->drop_px, l->drop, n, 0) + st->px * 0.36f);
}

/* ---- the foot of the page ---- */
/* Shares `budget` among the notes [from, to): whole if they fit, else a little to each, then line by
   line. Returns the height used. */
static int share(const Style *st, Layout *l, int from, int to, int budget) {
    int n = to - from, lh = st->note_line_h, rule = lh, between = lh / 4;
    if (!n) return 0;
    int avail = (budget - rule - between * (n - 1)) / lh, natural = 0, given = 0;
    for (int i = from; i < to; i++) natural += l->notes.d[i].lines.n;
    if (natural <= avail) {
        for (int i = from; i < to; i++) l->notes.d[i].shown = l->notes.d[i].lines.n;
        return rule + between * (n - 1) + natural * lh;
    }
    avail--;                                          /* a line to say there is more */
    for (int i = from; i < to; i++) {
        int want = l->notes.d[i].lines.n < 2 ? l->notes.d[i].lines.n : 2;
        if (want > avail - given) want = 0;
        l->notes.d[i].shown = want; given += want;
    }
    for (bool more = true; more;) {
        more = false;
        for (int i = from; i < to && given < avail; i++)
            if (l->notes.d[i].shown && l->notes.d[i].shown < l->notes.d[i].lines.n)
                l->notes.d[i].shown++, given++, more = true;
    }
    return rule + between * (n - 1) + (given + 1) * lh;
}
static int least(const Style *st, const Layout *l, int from, int to) {
    int n = to - from, lh = st->note_line_h, lines = 0;
    for (int i = from; i < to; i++) lines += l->notes.d[i].lines.n < 2 ? l->notes.d[i].lines.n : 2;
    return n ? lh + lh / 4 * (n - 1) + lines * lh : 0;
}
static int most(const Style *st, const Layout *l, int from, int to, int cap) {
    int n = to - from, lh = st->note_line_h, lines = 0;
    for (int i = from; i < to; i++) lines += l->notes.d[i].lines.n;
    int want = n ? lh + lh / 4 * (n - 1) + lines * lh : 0;
    return want < cap ? want : cap;
}
static int marks_on(const Layout *l, const Line *ln) {
    int n = 0;
    for (int k = ln->first; k < ln->first + ln->count; k++) n += l->runs.d[k].note >= 0;
    return n;
}
void layout_note(const Chapter *c, const char *mark, const Style *st, Layout *out) {
    Style s = *st;
    s.hang = (int)measure(&s, mark, strlen(mark), false) + s.px / 3;
    int none = 0;
    memset(out, 0, sizeof *out);
    for (int p = 0; p < c->paras.n; p++) break_para(c, p, &s, out, &none);
}
static void lay_notes(const Chapter *ch, const Style *st, Layout *l) {
    Style small = *st;
    small.px = st->note_px; small.line_h = st->note_line_h; small.indent = st->indent * st->note_px / st->px;
    for (int i = 0; i < ch->notes.n; i++) {
        const Note *nt = &ch->notes.d[i];
        Chapter c = {0};
        c.paras.d = nt->paras.d; c.paras.n = nt->paras.n;
        Layout one;
        layout_note(&c, nt->mark, &small, &one);
        NoteLay nl = {0};
        nl.runs.d = one.runs.d; nl.runs.n = one.runs.n; nl.runs.cap = one.runs.cap;
        nl.lines.d = one.lines.d; nl.lines.n = one.lines.n; nl.lines.cap = one.lines.cap;
        PUSH(l->notes, nl);
    }
}
static void paginate(const Style *st, Layout *l) {
    int at = 0, note = 0;
    do {
        int room = (l->pages.n ? st->lines : st->first_lines) * st->line_h;
        int cap = st->lines * st->line_h / 2;
        if (cap > room * 2 / 3) cap = room * 2 / 3;
        Page pg = {.first = at, .note = note};
        while (at < l->lines.n) {
            /* a picture and its caption are never parted */
            int end = at + 1, h = l->lines.d[at].h, marks = marks_on(l, &l->lines.d[at]);
            if (l->lines.d[at].pic >= 0)
                while (end < l->lines.n && l->lines.d[end].small) h += l->lines.d[end++].h;
            int have = note + pg.notes;
            if (have + marks > l->notes.n) marks = l->notes.n - have;
            bool fits = pg.used + h + most(st, l, note, have + marks, cap) <= room;
            /* a note's own line may stay though the note must then be cut short */
            bool tight = !fits && marks && pg.used + h + least(st, l, note, have + marks) <= room
                         && least(st, l, note, have + marks) <= cap;
            if (!fits && !tight && pg.count) break;
            for (int i = at; i < end; i++) pg.words += l->lines.d[i].count;
            pg.count += end - at; pg.used += h; pg.notes += marks; at = end;
            if (tight) break;
        }
        int budget = room - pg.used < cap ? room - pg.used : cap;
        if (pg.notes && budget < least(st, l, note, note + pg.notes)) budget = least(st, l, note, note + pg.notes);
        pg.foot = share(st, l, note, note + pg.notes, budget);
        note += pg.notes;
        PUSH(l->pages, pg);
    } while (at < l->lines.n);
}
void layout_chapter(const Chapter *ch, const Style *st, Layout *l) {
    memset(l, 0, sizeof *l);
    Style run = *st;
    if (ch->cont) run.first_lines = run.lines;                  /* no heading: the text simply goes on */
    st = &run;
    l->drop[0] = 0;
    if (!ch->cont) pick_drop(ch, st, l);
    lay_notes(ch, st, l);
    int note = 0;
    for (int i = 0; i < ch->paras.n; i++) break_para(ch, i, st, l, &note);
    paginate(st, l);
    Page *last = &l->pages.d[l->pages.n - 1];
    int room = (l->pages.n > 1 ? st->lines : st->first_lines) * st->line_h;
    if (room - last->used - last->foot < st->end_lines * st->line_h) {
        Page pg = {.first = l->lines.n, .note = l->notes.n};
        PUSH(l->pages, pg);
        l->end_on_own_page = true;
    }
}

void layout_free(Layout *l) {
    for (int i = 0; i < l->notes.n; i++) { free(l->notes.d[i].runs.d); free(l->notes.d[i].lines.d); }
    free(l->runs.d); free(l->lines.d); free(l->pages.d); free(l->notes.d);
    memset(l, 0, sizeof *l);
}

bool layout_start(const Layout *l, int page, int *para, int *off) {
    Page pg = l->pages.d[page];
    for (int i = pg.first; i < pg.first + pg.count; i++) {
        Line ln = l->lines.d[i];
        if (ln.pic >= 0) { *para = ln.para; *off = 0; return true; }
        if (ln.count) { *para = l->runs.d[ln.first].para; *off = l->runs.d[ln.first].start; return true; }
    }
    return false;
}
int layout_find(const Layout *l, int para, int off) {
    int best = 0, p_, o_;
    for (int p = 0; p < l->pages.n; p++) {
        if (!layout_start(l, p, &p_, &o_)) continue;
        if (p_ < para || (p_ == para && o_ <= off)) best = p;
    }
    return best;
}
