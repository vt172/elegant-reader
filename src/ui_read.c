/* Reading screens: the page and its notes, pictures, the menu, Contents and the title page. */
#include "ui_internal.h"

/* ---------------- reading screens ---------------- */
/* Unpacked, a picture takes several bytes a pixel. */
static bool picture_fits(Ui *u, int pic) {
    const Picture *p = &u->book->chapters.d[u->lay_chapter].pics.d[pic];
    long spare = u->cfg.memory ? u->cfg.memory() : 0, pixels = (long)p->w * p->h;
    return pixels <= (24L << 20) && (spare <= 0 || pixels * 6 < spare);
}
static char *picture_data(Ui *u, int pic, size_t *len) {
    Zip *z = zip_open(u->lib.books.d[u->cur].path);
    char *data = z ? zip_read(z, u->book->chapters.d[u->lay_chapter].pics.d[pic].name, len) : NULL;
    zip_close(z);
    return data;
}
/* One line of runs, in device pixels, its middle set in a line h tall. */
static void draw_line(Ui *u, char *const *paras, const Run *runs, Line ln, int px, float x, float y, int h) {
    float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
    float base = y + (h - asc - desc) / 2 + asc;
    for (int k = ln.first; k < ln.first + ln.count; k++) {
        Run r = runs[k];
        const char *p = paras[r.para] + r.start;
        char tmp[256];
        int len = r.len;
        if (r.hyphen && len < 254) { memcpy(tmp, p, len); tmp[len++] = '-'; p = tmp; }
        if (r.note >= 0) text_draw(u->c, F_REGULAR, u->style.note_px, x + r.x + 1, base - px * .36f, p, len, 0, INK);
        else text_draw(u->c, r.italic ? F_ITALIC : F_REGULAR, px, x + r.x, base, p, len, 0, INK);
    }
}
static void draw_runs(Ui *u, int first_line, int count, float top) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    float y = top * u->s;
    for (int i = 0; i < count; i++) {
        Line ln = u->lay.lines.d[first_line + i];
        if (ln.pic >= 0) {
            size_t len;
            char *data = picture_data(u, ln.pic, &len);
            int x = (int)(60 * u->s) + (u->style.width - ln.pic_w) / 2, at = (int)y + (ln.h - ln.pic_h) / 2;
            /* a caption takes the lower margin, so the picture sits against the upper one */
            if (!picture_fits(u, ln.pic)) T(u, 60, (at + ln.pic_h / 2) / u->s - 15, 416, F_ITALIC, 20, 30, CENTER, 0, "A picture too large to show.");
            else if (data) image_draw(u->c, data, len, x, at, ln.pic_w, ln.pic_h);
            free(data);
            /* the middle of it opens it; the sides still turn the page */
            float t = at / u->s, h = ln.pic_h / u->s;
            if (t < 90) h -= 90 - t, t = 90;
            if (h > 0) btn(u, 134, t, 268, h, A_PLATE, ln.pic);
        } else draw_line(u, ch->paras.d, u->lay.runs.d, ln, ln.small ? u->style.note_px : u->style.px, 60 * u->s, y,
                         ln.small ? u->style.note_line_h : u->style.line_h);
        y += ln.h;
    }
}
/* The page's notes, at its foot, under a short rule. */
static void draw_foot(Ui *u, Page pg) {
    if (!pg.notes) return;
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int px = u->style.note_px, lh = u->style.note_line_h;
    float left = 60 * u->s, top = 668 * u->s - pg.foot, y = top + lh;
    bool cut = false;
    int unshown = 0;
    box(u, 60, (top + lh / 2) / u->s, 60, 1, INK);
    for (int i = pg.note; i < pg.note + pg.notes; i++) {
        const NoteLay *nl = &u->lay.notes.d[i];
        const Note *nt = &ch->notes.d[i];
        if (!nl->shown) { unshown++; continue; }
        float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
        text_draw(u->c, F_REGULAR, px * 4 / 5, left, y + (lh - asc - desc) / 2 + asc - px * .3f, nt->mark, strlen(nt->mark), 0, INK);
        for (int k = 0; k < nl->shown; k++, y += lh) {
            Line ln = nl->lines.d[k];
            bool last = k == nl->shown - 1 && nl->shown < nl->lines.n;
            if (!last) { draw_line(u, nt->paras.d, nl->runs.d, ln, px, left, y, lh); continue; }
            /* room made for the invitation, straight after the last word that stays */
            const char *on = "\xE2\x80\xA6 read on";
            float room = u->style.width - text_width(F_ITALIC, px, on, strlen(on), 0) - px / 3, end = 0;
            int keep = 0;
            while (keep < ln.count && nl->runs.d[ln.first + keep].x + nl->runs.d[ln.first + keep].w <= room)
                end = nl->runs.d[ln.first + keep].x + nl->runs.d[ln.first + keep].w, keep++;
            ln.count = keep;
            draw_line(u, nt->paras.d, nl->runs.d, ln, px, left, y, lh);
            text_draw(u->c, F_ITALIC, px, left + end + (keep ? px / 4 : 0), y + (lh - asc - desc) / 2 + asc, on, strlen(on), 0, INK);
            cut = true;
        }
        y += lh / 4;
    }
    if (unshown) {
        char more[64];
        snprintf(more, sizeof more, "and %s more \xE2\x80\xA6 read on", number_word(unshown));
        T(u, 60, (y - lh / 4) / u->s, 416, F_ITALIC, px / u->s, lh / u->s, LEFT, 0, more);
        cut = true;
    }
    if (cut) btn(u, 40, top / u->s, 456, 676 - top / u->s, A_NOTES, 0);
}
/* A picture by itself, as large as the page allows. */
void draw_plate(Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    const Picture *pic = &ch->pics.d[u->plate];
    const char *cap = ch->paras.d[pic->para] + 1;
    float w = 512, h = w * pic->h / pic->w, most = *cap ? 620 : 690;
    if (h > most) { w = w * most / h; h = most; }
    float y = (*cap ? 340 : 362) - h / 2;
    size_t len;
    char *data = picture_data(u, u->plate, &len);
    if (data && picture_fits(u, u->plate)) image_draw(u->c, data, len, (int)((268 - w / 2) * u->s), (int)(y * u->s), (int)(w * u->s), (int)(h * u->s));
    free(data);
    if (*cap) {
        char lines[3][200], plain[600];
        int n = 0;
        for (const char *p = cap; *p && n < 599; p++) if ((unsigned char)*p > PARA_MARKS) plain[n++] = *p;
        plain[n] = 0;
        int k = wrap(u, plain, F_ITALIC, 19, 0, 440, lines, 2);
        for (int i = 0; i < k; i++) T(u, 40, y + h + 14 + i * 27, 456, F_ITALIC, 19, 27, CENTER, 0, lines[i]);
    }
    btn(u, 0, 0, 536, 724, A_BACK, 0);
}
/* All of this page's notes, whole, set for reading; as many leaves as they need. */
void draw_leaf(Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    Page pg = u->lay.pages.d[u->page];
    int px = u->style.px * 18 / 19, lh = u->style.line_h * 26 / 28;
    float left = 60 * u->s, bottom = 640 * u->s, y = 48 * u->s;
    int leaf = 0, leaves = 1;
    Style st = u->style;
    st.px = px; st.line_h = lh; st.indent = u->style.indent * 18 / 19;
    for (int pass = 0; pass < 2; pass++) {             /* count the leaves, then draw one */
        y = 48 * u->s; leaf = 0;
        for (int i = pg.note; i < pg.note + pg.notes; i++) {
            const Note *nt = &ch->notes.d[i];
            Chapter c = {0};
            c.paras.d = nt->paras.d; c.paras.n = nt->paras.n;
            /* the same breaking as the page, at the leaf's size */
            Layout one;
            Style broad = st;
            broad.lines = broad.first_lines = 10000;
            layout_note(&c, nt->mark, &broad, &one);
            for (int k = 0; k < one.lines.n; k++) {
                if (y + lh > bottom) { leaf++; y = 48 * u->s; }
                if (pass && leaf == u->leaf) {
                    if (!k) text_draw(u->c, F_REGULAR, px * 4 / 5, left, y + lh * .55f, nt->mark, strlen(nt->mark), 0, INK);
                    draw_line(u, nt->paras.d, one.runs.d, one.lines.d[k], px, left, y, lh);
                }
                y += lh;
            }
            y += lh / 2;
            layout_free(&one);
        }
        if (!pass) { leaves = leaf + 1; clamp_page(&u->leaf, leaves); }
    }
    turning(u, u->leaf, leaves);
    char back[48];
    snprintf(back, sizeof back, "back to page %d", global_page(u));
    T(u, 60, FOOT, 416, F_ITALIC, 22, 40, CENTER, 0, back);
    btn(u, 178, FOOT - 20, 180, 80, A_BACK, 0);
}
float page_top(Ui *u) { return u->page || u->book->chapters.d[u->lay_chapter].cont ? 56 : 300; }

void draw_page(Ui *u, bool folio) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    Page pg = u->lay.pages.d[u->page];
    if (!u->uncounted) edges(u, fraction(u));
    int battery = u->cfg.dev.battery();
    bool low = battery >= 0 && battery <= 15 && !u->cfg.dev.charging();
    if (folio)                                  /* the running head: the book, or a warning in its place */
        T(u, 60, 18, 416, F_ITALIC, 18, 0, CENTER, 0, low ? "Battery low. Time to charge."
          : fit(u, F_ITALIC, 18, 0, lib_shown(u->lib.books.d[u->cur].title), 416));
    if (!u->page && !ch->cont) {
        char num[16]; const char *name;
        split_title(ch->title, num, sizeof num, &name);
        if (num[0]) T(u, 0, 88, 536, F_REGULAR, 96, 100, CENTER, 0, num);
        float y = num[0] ? 200 : 150;
        /* wrap a long chapter title over two lines */
        if (*name && tw(u, F_ITALIC, 30, name, 0) > 440) {
            int n = strlen(name), cut = n / 2;
            while (cut > 0 && name[cut] != ' ') cut--;
            if (cut) {
                char *a = xstrndup(name, cut);
                T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, a, 440));
                T(u, 0, y + 38, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, name + cut + 1, 440));
                free(a);
            } else T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, name, 440));
        } else if (*name) T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, name);
        if (u->lay.drop[0]) {                           /* baseline sits on the third line */
            int px = u->style.px;
            float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
            float base = 300 * u->s + 2 * u->style.line_h + (u->style.line_h - asc - desc) / 2 + asc;
            text_draw(u->c, F_REGULAR, u->style.drop_px, 60 * u->s, base, u->lay.drop, strlen(u->lay.drop), 0, INK);
        }
    }
    draw_runs(u, pg.first, pg.count, page_top(u));
    draw_foot(u, pg);
    bool brief = ch->paras.n <= 2 && u->lay.pages.n <= 2;   /* an epigraph or part opener */
    bool goes_on = u->lay_chapter + 1 < u->book->chapters.n && u->book->chapters.d[u->lay_chapter + 1].cont;
    if (u->page == u->lay.pages.n - 1 && !brief && !goes_on) {      /* chapter end */
        float used = pg.used / u->s;
        float y = pg.count ? page_top(u) + used + 30 : 320;
        T(u, 0, y, 536, F_REGULAR, 40, 0, CENTER, 0, "\xE2\x9D\xA6");
        char a[96], b[96];
        int mins = (int)(u->chapter_seconds / 60 + .5);
        if (mins < 1) snprintf(a, sizeof a, "You have reached the end of this chapter.");
        else snprintf(a, sizeof a, "You read this chapter in %d minute%s.", mins, mins == 1 ? "" : "s");
        b[0] = 0;
        if (u->lay_chapter + 1 < u->book->chapters.n) {
            const Chapter *nx = &u->book->chapters.d[u->lay_chapter + 1];
            int words = 0;
            for (int i = 0; i < nx->paras.n; i++) {
                words++;
                for (const char *p = nx->paras.d[i]; *p; p++) if (*p == ' ') words++;
            }
            int m = (words + lib_wpm(&u->lib) / 2) / lib_wpm(&u->lib);
            if (m < 1) m = 1;
            snprintf(b, sizeof b, "The next is %s%d minute%s.", m <= 5 ? "short: about " : "about ", m, m == 1 ? "" : "s");
        }
        T(u, 0, y + 68, 536, F_ITALIC, 22, 30, CENTER, 0, a);
        T(u, 0, y + 98, 536, F_ITALIC, 22, 30, CENTER, 0, b);
    }
    if (folio && !u->uncounted) {
        char n[16];
        snprintf(n, sizeof n, "%d", global_page(u));
        T(u, 60, 676, 416, F_REGULAR, 17, 0, CENTER, 0, n);
    }
}
void draw_menu(Ui *u) {
    draw_page(u, false);
    box(u, 60, 14, 416, 36, 255);
    way(u, LEFT, "LIBRARY", A_HOME, 0);
    way(u, CENTER, "CONTENTS", A_CONTENTS, 0);
    way(u, RIGHT, "DEVICE", A_DEVICE, 0);
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int words = 0;
    for (int i = u->page + 1; i < u->lay.pages.n; i++) words += u->lay.pages.d[i].words;
    words += u->lay.pages.d[u->page].words / 2;
    int m = (words + lib_wpm(&u->lib) - 1) / lib_wpm(&u->lib);
    char num[16], s[320]; const char *name;
    split_title(ch->title, num, sizeof num, &name);
    if (m < 1) m = 1;
    snprintf(s, sizeof s, "%s%s%d minute%s left", fit(u, F_ITALIC, 22, 0, name, 280), *name ? " \xC2\xB7 " : "",
             m, m == 1 ? "" : "s");
    box(u, 60, 674, 416, 44, 255);
    T(u, 0, 682, 536, F_ITALIC, 22, 0, CENTER, 0, s);
    btn(u, 0, 90, 536, 560, A_MENU_HIDE, 0);
}
/* Where a contents title must break to fit two lines; 0 if it fits on one. */
static int title_break(Ui *u, const char *name, float max) {
    if (tw(u, F_REGULAR, 24, name, 0) <= max) return 0;
    char tmp[256];
    int best = 0;
    for (int i = 1; name[i] && i < 250; i++)
        if (name[i] == ' ') {
            memcpy(tmp, name, i); tmp[i] = 0;
            if (tw(u, F_REGULAR, 24, tmp, 0) > max) break;
            best = i;
        }
    return best;
}
/* "Book One: The History of a Family" -> "Book One" over "The History of a Family" */
static const char *split_part(const char *title, char *label, size_t n) {
    static const char *kinds[] = {"part ", "book ", "volume "};
    label[0] = 0;
    for (int k = 0; k < 3; k++) {
        size_t len = strlen(kinds[k]);
        if (strncasecmp(title, kinds[k], len)) continue;
        const char *end = title + len;
        while (*end && !strchr(" .:,", *end) && strncmp(end, "\xE2\x80", 2)) end++;
        const char *rest = end;
        for (;;) {
            if (*rest && strchr(" .:,-", *rest)) rest++;
            else if (!strncmp(rest, "\xE2\x80\x94", 3) || !strncmp(rest, "\xE2\x80\x93", 3)) rest += 3;
            else break;
        }
        if (!*rest || (size_t)(end - title) >= n) break;
        snprintf(label, n, "%.*s", (int)(end - title), title);
        return rest;
    }
    return title;
}
/* One line of the Contents: a part's heading, or a chapter. */
typedef struct { int chapter, part; bool heading; } TocRow;
typedef VEC(TocRow) TocRows;
/* Parts are headings over their chapters, all of them laid open. */
static void contents_entries(Ui *u, TocRows *out) {
    const Book *b = u->book;
    for (int i = 0; i < b->chapters.n; i++) {
        const Chapter *c = &b->chapters.d[i];
        if (!c->part) { TocRow e = {i, 0, false}; PUSH(*out, e); continue; }
        if (!i || b->chapters.d[i - 1].part != c->part) {
            TocRow e = {i, c->part, true};
            PUSH(*out, e);
        }
        if (!c->opens && !c->cont) { TocRow e = {i, c->part, false}; PUSH(*out, e); }
    }
}
/* A chapter's name, split over two lines if it must be. */
static const char *entry_name(Ui *u, int i, char *num, size_t nn, char *label, size_t ln) {
    const char *name;
    split_title(u->book->chapters.d[i].title, num, nn, &name);
    if (!*name) {                     /* "Chapter I" with nothing after it */
        if (num[0]) snprintf(label, ln, "Chapter %s", num);
        else snprintf(label, ln, "Part %s", number_word(i + 1));
        name = label;
    }
    return name;
}
#define CONTENTS_TOP 74
#define LEAF 492                 /* your place is marked in the margin, past the page number */
#define CONTENTS_END 640
/* A book with parts sets what stands outside them as large as their headings. */
static float entry_height(Ui *u, const TocRow *e, bool follows_chapter) {
    char num[16], label[64];
    if (e->heading) {
        split_part(u->book->parts.d[e->part - 1], label, sizeof label);
        return (label[0] ? 66 : 50) + (follows_chapter ? 16 : 0);
    }
    if (!e->part && u->book->parts.n) return 50 + (follows_chapter ? 16 : 0);
    return title_break(u, entry_name(u, e->chapter, num, sizeof num, label, sizeof label), e->part ? 306 : 324) ? 68 : 40;
}
static void page_number(Ui *u, int chapter, float y, Face f) {
    int start = 0;
    for (int i = 0; i < chapter; i++) start += u->chapter_pages.d[i];
    char pg[16];
    snprintf(pg, sizeof pg, "%d", start + 1);
    T(u, 60, y, 416, f, 18, 30, RIGHT, 0, pg);
}
void draw_contents(Ui *u) {
    int head = u->lay_chapter;                       /* the piece being read belongs to its first */
    while (head > 0 && u->book->chapters.d[head].cont) head--;
    way(u, LEFT, "BACK", A_BACK, 0);
    way(u, CENTER, "CONTENTS", A_BACK, 0);
    TocRows all = {0};
    contents_entries(u, &all);
    /* cut into pages by height; open on the one that holds your place */
    VEC(int) first = {0};
    int mine = -1;
    float y = CONTENTS_TOP;
    for (int k = 0; k < all.n; k++) {
        TocRow *e = &all.d[k];
        bool after = k && !all.d[k - 1].heading && all.d[k - 1].part;
        float h = entry_height(u, e, after);
        /* a heading takes its first chapter with it */
        float keep = e->heading && k + 1 < all.n && !all.d[k + 1].heading ? entry_height(u, &all.d[k + 1], false) : 0;
        if (!first.n || y + h + keep > CONTENTS_END) { PUSH(first, k); y = CONTENTS_TOP; h = entry_height(u, e, false); }
        y += h;
        const Chapter *cur = &u->book->chapters.d[u->lay_chapter];
        if (e->heading ? cur->opens && cur->part == e->part : e->chapter == head) mine = first.n - 1;
    }
    if (u->contents_find && mine >= 0) u->contents_page = mine;
    u->contents_find = false;
    int pages = u->contents_pages = first.n;
    if (u->contents_page >= pages) u->contents_page = pages - 1;
    if (u->contents_page < 0) u->contents_page = 0;

    y = CONTENTS_TOP;
    int from = pages ? first.d[u->contents_page] : 0, to = u->contents_page + 1 < pages ? first.d[u->contents_page + 1] : all.n;
    for (int k = from; k < to; k++) {
        TocRow *e = &all.d[k];
        bool after = k > from && !all.d[k - 1].heading && all.d[k - 1].part;
        float h = entry_height(u, e, after), top = y;
        if (e->heading || (!e->part && u->book->parts.n)) {
            if (after) y += 16;
            char label[64], num[16], other[64];
            const char *name = e->heading ? split_part(u->book->parts.d[e->part - 1], label, sizeof label)
                                          : entry_name(u, e->chapter, num, sizeof num, other, sizeof other);
            if (!e->heading) label[0] = 0;
            const Chapter *cur = &u->book->chapters.d[u->lay_chapter];
            bool here = e->heading ? cur->opens && cur->part == e->part
                                   : e->chapter == head;
            Face f = here ? F_ITALIC : F_REGULAR;
            if (label[0]) { T(u, 60, y, 370, F_ITALIC, 17, 22, LEFT, 0, label); y += 20; }
            T(u, 60, y, 370, f, 30, 40, LEFT, 0, fit(u, f, 30, 0, name, 360));
            if (here) T(u, LEAF, y + 6, 30, F_REGULAR, 20, 30, LEFT, 0, "\xE2\x9D\xA6");
            page_number(u, e->chapter, y + 6, f);
            btn(u, 40, top, 456, h, A_CHAPTER, e->chapter);
        } else {
            char num[16], label[64], line[256];
            const char *name = entry_name(u, e->chapter, num, sizeof num, label, sizeof label);
            float x = e->part ? 108 : 90, room = e->part ? 306 : 324;
            bool here = e->chapter == head;
            Face f = here ? F_ITALIC : F_REGULAR;
            T(u, x - 30, y + 3, 30, f, 18, 30, LEFT, 0, num);
            int cut = title_break(u, name, room);
            float at = y;
            if (cut) {
                snprintf(line, sizeof line, "%.*s", cut, name);
                T(u, x, at, room + 20, f, 23, 28, LEFT, 0, line);
                at += 28; name += cut + 1;
            }
            T(u, x, at, room, f, 23, 32, LEFT, 0, fit(u, f, 23, 0, name, room));
            if (here) T(u, LEAF, y + 2, 30, F_REGULAR, 19, 30, LEFT, 0, "\xE2\x9D\xA6");
            page_number(u, e->chapter, y + 2, f);
            btn(u, 40, top - 4, 456, h, A_CHAPTER, e->chapter);
        }
        y = top + h;
    }
    free(all.d);
    free(first.d);
    deed(u, "search", A_SEARCH_BOOK, 0);
    turning(u, u->contents_page, pages);
}
void draw_title(Ui *u) {
    LBook *b = current(u);
    char lines[3][200], pages[32];
    int k = wrap(u, lib_shown(b->title), F_REGULAR, 40, 0, 416, lines, 3), n = total_pages(u);
    if (k > 3) k = 3;
    float y = 280 - k * 25;
    way(u, LEFT, "BACK", A_BACK, 0);
    for (int i = 0; i < k; i++, y += 50)
        T(u, 60, y, 416, F_REGULAR, 40, 50, CENTER, 0, fit(u, F_REGULAR, 40, 0, lines[i], 416));
    T(u, 60, y + 14, 416, F_ITALIC, 24, 32, CENTER, 0, fit(u, F_ITALIC, 24, 0, b->by, 416));
    snprintf(pages, sizeof pages, n == 1 ? "1 page" : "%d pages", n);
    T(u, 60, y + 62, 416, F_REGULAR, 20, 28, CENTER, 0, pages);
    /* plain type, close under what it opens */
    T(u, 60, y + 132, 416, F_REGULAR, 32, 44, CENTER, 0, "Open");
    btn(u, 178, y + 112, 180, 84, A_BEGIN, 0);
}
void draw_heavy(Ui *u) {
    char lines[3][200];
    int k = wrap(u, lib_shown(u->lib.books.d[u->heavy].title), F_REGULAR, 30, 0, 416, lines, 3);
    way(u, LEFT, "BACK", A_BACK, 0);
    for (int i = 0; i < k && i < 2; i++) T(u, 60, 210 + i * 40, 416, F_REGULAR, 30, 40, CENTER, 0, lines[i]);
    T(u, 60, 320, 416, F_ITALIC, 22, 32, CENTER, 0, "Too large for the memory there is to spare.");
    T(u, 60, 386, 416, F_REGULAR, 20, 30, CENTER, 0, "Restart and try once more. If it still will not fit,");
    T(u, 60, 416, 416, F_REGULAR, 20, 30, CENTER, 0, "divide the book in two on your computer.");
    deed(u, "Restart", A_RESTART, 0);
}
void draw_opening(Ui *u) {
    char lines[3][200];
    int k = wrap(u, lib_shown(u->lib.books.d[u->opening].title), F_REGULAR, 30, 0, 416, lines, 3);
    if (k > 2) k = 2;
    for (int i = 0; i < k; i++)
        T(u, 60, 310 - k * 20 + i * 40, 416, F_REGULAR, 30, 40, CENTER, 0, fit(u, F_REGULAR, 30, 0, lines[i], 416));
    T(u, 60, 318 + k * 20, 416, F_ITALIC, 22, 30, CENTER, 0, "A long one. Give it a moment.");
    if (u->cfg.stop) deed(u, "Cancel", A_NONE, 0);
}
