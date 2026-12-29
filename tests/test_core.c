#include "epub.h"
#include "layout.h"
#include "hyph.h"
#include "library.h"
#include "dict.h"
#include "ui.h"
#include "counts.h"
#include "search.h"
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

static int checks;
#define OK(x) do { checks++; if (!(x)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static char books[512], data[512];
static const char *book(const char *n) { static char p[600]; snprintf(p, sizeof p, "%s/%s", books, n); return p; }

static void test_epub(void) {
    Book *b = epub_open(book("moby.epub"), false);
    OK(b && !strcmp(b->title, "Moby-Dick") && !strcmp(b->author, "Herman Melville"));
    OK(b->chapters.n == 4);
    OK(!strcmp(b->chapters.d[1].title, "CHAPTER 42. The Whiteness of the Whale"));
    OK(b->chapters.d[1].paras.n == 13);                       /* heading is not body text */
    OK(!strncmp(b->chapters.d[1].paras.d[0], "Aside from those", 16));
    OK(strstr(b->chapters.d[1].paras.d[12], "\x01" "fiery hunt" "\x02"));
    epub_free(b);
    b = epub_open(book("persuasion.epub"), false);            /* two chapters inside one file */
    OK(b && b->chapters.n == 2 && !strcmp(b->chapters.d[1].title, "Two") && b->chapters.d[1].paras.n == 8);
    epub_free(b);
    b = epub_open(book("frankenstein.epub"), false);          /* no table of contents */
    OK(b && b->chapters.n == 1 && !strcmp(b->chapters.d[0].title, "Letter 1"));
    epub_free(b);
    b = epub_open(book("../candide.epub"), false);
    OK(b && b->lang && !strcmp(b->lang, "fr-FR"));
    epub_free(b);
    OK(!epub_open("/nonexistent.epub", false));
    FILE *f = fopen(book("../broken.epub"), "w"); fputs("not a zip file", f); fclose(f);
    OK(!epub_open(book("../broken.epub"), false));
}
static void test_hyphenation(void) {
    bool can[64];
    hyph_word("intensity", 9, can);
    OK(can[2] && !can[1] && !can[8]);                         /* in-tensity, never one letter */
    hyph_word("the", 3, can);
    OK(!can[1] && !can[2]);
}
/* Every letter of the chapter appears exactly once, in order, inside the column. */
static void check_layout(const Chapter *ch, const Style *st) {
    Layout l;
    layout_chapter(ch, st, &l);
    Str want = {0}, got = {0};
    for (int i = 0; i < ch->paras.n; i++)
        for (const char *p = ch->paras.d[i]; *p; p++) if ((unsigned char)*p > PARA_QUOTE && *p != ' ') str_add(&want, p, 1);
    str_add(&got, l.drop, strlen(l.drop));
    for (int i = 0; i < l.runs.n; i++) {
        Run r = l.runs.d[i];
        str_add(&got, ch->paras.d[r.para] + r.start, r.len);
        OK(r.x >= 0 && r.x + r.w <= st->width + 2);
    }
    OK(want.n == got.n && !memcmp(want.d, got.d, want.n));
    int lines = 0;
    for (int i = 0; i < l.pages.n; i++) {
        OK(l.pages.d[i].first == lines);
        OK(l.pages.d[i].count <= (i ? st->lines : st->first_lines));
        lines += l.pages.d[i].count;
    }
    OK(lines == l.lines.n);
    free(want.d); free(got.d);
    layout_free(&l);
}
static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w"); OK(f); fputs(text, f); fclose(f);
}
static void test_counts(void) {
    Style st = {44, 68, 832, 61, 18, 10, 252, 5, 37, 55, 0};
    char copy[700], dir[700], blocked[700], file[1400];
    snprintf(copy, sizeof copy, "%s/counted.epub", data);
    snprintf(dir, sizeof dir, "%s/counts-test", data);
    mkdir(dir, 0755);
    size_t len; char *bytes = read_file(book("moby.epub"), &len);
    FILE *f = fopen(copy, "wb"); OK(bytes && f); fwrite(bytes, 1, len, f); fclose(f); free(bytes);
    CountsKey k = {dir, copy, "1.0", &st, 0, 0};
    OK(counts_stamp(&k));
    int got[4] = {0}, want[4] = {3, 5, 7, 2};
    char cmd[800]; snprintf(cmd, sizeof cmd, "rm -rf '%s/counts'", dir); OK(!system(cmd));
    OK(!counts_load(&k, got, 4));
    counts_save(&k, want, 4);
    OK(counts_load(&k, got, 4) && !memcmp(got, want, sizeof want));
    CountsKey other = k; other.version = "1.1";
    OK(!counts_load(&other, got, 4));
    for (int i = 0; i < 10; i++) {          /* every field but the layout's own */
        Style changed = st;
        ((int *)&changed)[i]++;
        other = k; other.style = &changed;
        OK(!counts_load(&other, got, 4));
    }
    OK(!counts_load(&k, got, 3));
    struct stat was; OK(!stat(copy, &was));
    struct utimbuf later = {was.st_atime, was.st_mtime + 10}, back = {was.st_atime, was.st_mtime};
    OK(!utime(copy, &later)); other = k; OK(counts_stamp(&other) && !counts_load(&other, got, 4));
    f = fopen(copy, "ab"); fputc(0, f); fclose(f);
    OK(!utime(copy, &back)); other = k; OK(counts_stamp(&other) && !counts_load(&other, got, 4));
    OK(counts_stamp(&k));
    /* damaged files */
    counts_save(&k, want, 4);
    snprintf(cmd, sizeof cmd, "ls '%s'/counts/*", dir);
    FILE *p = popen(cmd, "r"); OK(p && fgets(file, sizeof file, p)); pclose(p);
    file[strcspn(file, "\n")] = 0;
    char *whole = read_file(file, NULL); OK(whole);
    char *body = strchr(whole, '\n') + 1;
    static const char *const bad[] = {"3\n5\n", "3\n5\nseven\n2\n", "3\n5\n0\n2\n", "3\n5\n7\n2"};
    for (int i = 0; i < 4; i++) {
        char text[1600];
        snprintf(text, sizeof text, "%.*s%s", (int)(body - whole), whole, bad[i]);
        write_file(file, text);
        OK(!counts_load(&k, got, 4));
    }
    free(whole);
    snprintf(blocked, sizeof blocked, "%s/under", copy);      /* a path under a file cannot be made */
    other = k; other.data_dir = blocked;
    counts_save(&other, want, 4);
    OK(!counts_load(&other, got, 4));
}
static void test_parts(void) {
    const char *names[] = {"../parts-ncx.epub", "../parts-nav.epub"};
    for (int k = 0; k < 2; k++) {
        Book *b = epub_open(book(names[k]), false);
        OK(b && b->chapters.n == 3 && b->parts.n == 1);      /* the part's empty page is not a chapter */
        OK(!strcmp(b->parts.d[0], "Book One: A Family"));
        OK(!b->chapters.d[0].part && b->chapters.d[1].part == 1 && b->chapters.d[2].part == 1);
        epub_free(b);
    }
}
static void test_structure(void) {
    Book *b = epub_open(book("../structure.epub"), false);
    OK(b && b->chapters.n == 2);
    OK(b->start == 1);                                        /* past the front matter */
    Chapter *c = &b->chapters.d[1];
    OK(c->paras.n == 5);
    OK(c->paras.d[0][0] == PARA_QUOTE);                       /* epigraph */
    OK(c->paras.d[2][0] == PARA_HEAD && !strcmp(c->paras.d[2] + 1, "Confirmation Bias"));
    OK(c->paras.d[3][0] == PARA_HEAD && !strcmp(c->paras.d[3] + 1, "Keys to Human Nature"));
    Style st = {44, 68, 832, 61, 18, 10, 252, 5, 37, 56, 0};
    check_layout(c, &st);
    epub_free(b);
}
static void test_layout(void) {
    Book *b = epub_open(book("moby.epub"), false);
    Style st = {44, 68, 832, 61, 18, 10, 252, 5, 37, 56, 0};
    check_layout(&b->chapters.d[0], &st);
    Layout l;
    layout_chapter(&b->chapters.d[0], &st, &l);
    OK(!strcmp(l.drop, "A"));
    OK(layout_find(&l, 0, 0) == 0);
    Run r = l.runs.d[l.lines.d[l.pages.d[2].first].first];
    OK(layout_find(&l, r.para, r.start) == 2);                /* a saved place comes back */
    layout_free(&l);
    epub_free(b);
    char longword[400];
    memset(longword, 'w', sizeof longword - 1); longword[sizeof longword - 1] = 0;
    Chapter odd = {0};
    char *paras[] = {longword, "\xE2\x80\x9C" "Quoted openings keep their first letter large when the paragraph is long enough to wrap around it, as this one surely is by now." };
    odd.paras.d = paras; odd.paras.n = 2;
    Layout o;
    layout_chapter(&odd, &st, &o);                            /* must not loop or crash */
    OK(o.lines.n >= 2);
    layout_free(&o);
}
static void test_giant_chapter(void) {
    Book *b = epub_open(book("../giant.epub"), false);
    OK(b && b->chapters.n >= 2 && !b->chapters.d[0].cont && b->chapters.d[1].cont);
    OK(!strcmp(b->chapters.d[1].title, b->chapters.d[0].title));
    int paras = 0;
    for (int i = 0; i < b->chapters.n; i++) paras += b->chapters.d[i].paras.n;
    OK(paras == 2000);
    Style st = {44, 68, 832, 61, 18, 10, 252, 5, 37, 56, 0};
    Layout l;
    layout_chapter(&b->chapters.d[1], &st, &l);
    OK(!l.drop[0] && l.pages.n > 1);
    layout_free(&l);
    epub_free(b);
}
static void test_start(void) {
    Book *b = epub_open(book("../parts.epub"), false);
    OK(b && b->start == 0);                                   /* the first beginning, not a later one */
    epub_free(b);
}
static void test_notes(void) {
    Book *b = epub_open(book("../noted.epub"), false);
    OK(b && b->chapters.n >= 1);
    Chapter *c = &b->chapters.d[0];
    OK(!strncmp(c->paras.d[0], "Aside", 5));                 /* the title is not said twice */
    OK(c->notes.n == 3 && c->pics.n == 1);                    /* the page number is no note, the dot no picture */
    OK(!strcmp(c->notes.d[0].mark, "1") && !strcmp(c->notes.d[0].paras.d[0], "A short note, \x01" "briefly\x02."));
    OK(!strcmp(c->notes.d[1].mark, "2") && !strncmp(c->notes.d[1].paras.d[0], "Though", 6));
    OK(!strcmp(c->notes.d[2].mark, "3") && !strncmp(c->notes.d[2].paras.d[0], "And of all", 10));
    for (int i = 0; i < c->paras.n; i++) OK(!strstr(c->paras.d[i], "A short note"));
    OK(!strcmp(c->paras.d[c->pics.d[0].para] + 1, "The \x01Sperm\x02 Whale"));
    Style st = {44, 68, 832, 61, 18, 10, 252, 5, 37, 56, 0};
    Layout l;
    layout_chapter(c, &st, &l);
    int seen = 0;
    for (int i = 0; i < l.pages.n; i++) {
        Page pg = l.pages.d[i];
        OK(pg.used + pg.foot <= (i ? st.lines : st.first_lines) * st.line_h);
        for (int k = 0; k < pg.notes; k++) OK(l.notes.d[pg.note + k].shown >= 1);
        seen += pg.notes;
    }
    OK(seen == 3);                                            /* each on the page of its mark */
    layout_free(&l);
    epub_free(b);
}
static void test_library(void) {
    char path[600];
    snprintf(path, sizeof path, "%s/state.tsv", data); remove(path);
    Library *l = xcalloc(sizeof *l);
    lib_open(l, data, "assets");
    lib_scan(l, books);
    OK(l->books.n == 4);
    for (int s = 0; s < STAGES; s++) for (int i = 0; i < LINES_PER_STAGE; i++) OK(l->stock[s][i]);
    for (int i = 0; i < 4; i++) for (int j = 0; j < i; j++)
        OK(strcmp(lib_line(l, &l->books.d[i], 0), lib_line(l, &l->books.d[j], 0)));
    LBook *b = &l->books.d[0];
    OK(lib_stage(b, 1000) == ST_NOT_STARTED);
    b->opened = 1000; b->pages = 100; b->page = 10;
    OK(lib_stage(b, 1000) == ST_BEGUN);
    b->page = 60; OK(lib_stage(b, 1000) == ST_HALF);
    OK(lib_stage(b, 1000 + 31L * 86400) == ST_ASIDE);
    b->page = 100; b->finishes = 1; OK(lib_stage(b, 1000) == ST_FINISHED);
    char *line = xstrdup(lib_line(l, b, 1000)), *title = xstrdup(b->title);
    lib_save(l);
    Library *m = xcalloc(sizeof *m);
    lib_open(m, data, "assets");
    lib_scan(m, books);
    OK(m->books.n == 4 && !strcmp(m->books.d[0].title, title) && m->books.d[0].page == 100);
    OK(!strcmp(lib_line(m, &m->books.d[0], 1000), line));     /* lines are saved with the book */

    /* a book the companion app renamed is read again, once, and keeps its place */
    free(m->books.d[0].title); m->books.d[0].title = xstrdup("The old name");
    lib_save(m);
    char list[600];
    snprintf(list, sizeof list, "%s/retitled.txt", data);
    FILE *f = fopen(list, "w");
    fprintf(f, "%s\nnot-there.epub\n", m->books.d[0].path + strlen(books) + 1);
    fclose(f);
    Library *r = xcalloc(sizeof *r);
    lib_open(r, data, "assets");
    lib_scan(r, books);
    OK(!strcmp(r->books.d[0].title, title) && r->books.d[0].page == 100);
    lib_save(r);
    OK(access(list, F_OK) != 0);
}
static void test_dictionary(void) {
    Entry e = dict_lookup("build/dict", "Appalled");
    if (!e.text) { puts("note: no dictionary in build/dict, skipping"); return; }
    OK(!strcmp(e.word, "appall") || !strcmp(e.word, "appal") || !strcmp(e.word, "appalled"));
    free(e.word); free(e.text);
    e = dict_lookup("build/dict", "appall");   /* no pronunciation, etymology or quotations */
    OK(e.text && !strchr(e.text, '\\') && !strchr(e.text, '[') && !strstr(e.text, "Wyatt"));
    OK(strstr(e.text, "\x01" "verb") && strstr(e.text, "To make pale; to blanch."));
    free(e.word); free(e.text);
    e = dict_lookup("build/dict", "the");
    OK(e.text && !strstr(e.text, "before a vowel") && strstr(e.text, "A word placed before nouns"));
    free(e.word); free(e.text);
    e = dict_lookup("build/dict", "qqqzzzz");
    OK(!e.text);
}
/* The Littré add-on: sorted "word TAB offset TAB length" and "form TAB headword..." files. */
static void test_littre(void) {
    char dir[600], path[700];
    snprintf(dir, sizeof dir, "%s/littre", data);
    mkdir(dir, 0755);
    Entry e = dict_lookup_fr("/nonexistent", "aimer");
    OK(!e.word && !e.text);                                   /* not installed */
    static const char *heads[][2] = {                         /* in byte order */
        {"aimer", "\x01v. a.\nAvoir de l'affection.\n\x02« J'aime » RAC.\n"},
        {"homme", "\x01s. m.\nAnimal raisonnable.\n"},
        {"porte", "\x01s. f.\nOuverture.\n"},
        {"porter", "\x01v. a.\nSoutenir un fardeau.\n"},
        {"école", "\x01s. f.\nLieu o\xc3\xb9 l'on enseigne.\n"}};
    snprintf(path, sizeof path, "%s/littre.dict", dir); FILE *d = fopen(path, "wb");
    snprintf(path, sizeof path, "%s/littre.index", dir); FILE *x = fopen(path, "wb");
    for (int i = 0; i < 5; i++) {
        fprintf(x, "%s\t%ld\t%zu\n", heads[i][0], ftell(d), strlen(heads[i][1]));
        fputs(heads[i][1], d);
    }
    fclose(d); fclose(x);
    snprintf(path, sizeof path, "%s/littre.forms", dir); x = fopen(path, "wb");
    fputs("aimaient\taimer\nhommes\thomme\nporte\tporter\tporte\nportes\tporte\tporter\n", x);
    fclose(x);
#define FINDS(held, head) do { e = dict_lookup_fr(dir, held); OK(e.word && !strcmp(e.word, head) && e.text); \
        free(e.word); free(e.text); } while (0)
    FINDS("aimer", "aimer");
    FINDS("Aimaient", "aimer");
    FINDS("École", "école");                                  /* capitals with accents */
    FINDS("l\xe2\x80\x99homme", "homme");                     /* elision */
    FINDS("L'Homme,", "homme");
    FINDS("« hommes »", "homme");
    FINDS("qu'aimaient", "aimer");
    FINDS("aimaient-ils", "aimer");                           /* inversion */
    e = dict_lookup_fr(dir, "portes");                        /* noun and verb: both, each named */
    OK(!strcmp(e.word, "porte") && strstr(e.text, "Ouverture.") && strstr(e.text, "\x03porter\n\x01v. a."));
    free(e.word); free(e.text);
    e = dict_lookup_fr(dir, "porte");                         /* commonest first, neither twice */
    OK(!strcmp(e.word, "porter") && strstr(e.text, "\x03porte\n") && !strstr(e.text, "\x03porter"));
    free(e.word); free(e.text);
    e = dict_lookup_fr(dir, "Qqqzz");
    OK(e.word && !strcmp(e.word, "qqqzz") && !e.text);        /* installed, not found */
    free(e.word);
#undef FINDS
}
/* A book's mark is often missing or wrong: the words themselves say whether they are French. */
static void test_french_text(void) {
    char *fr[] = {"Il y avait en Westphalie, dans le ch\xc3\xa2teau de M. le baron, un jeune gar\xc3\xa7on \xc3\xa0 qui la nature "
                  "avait donn\xc3\xa9 les m\xc5\x93urs les plus douces. Sa physionomie annon\xc3\xa7\x61it son \xc3\xa2me. Il avait le jugement "
                  "assez droit, avec l\xe2\x80\x99" "esprit le plus simple ; c\xe2\x80\x99" "est, je crois, pour cette raison qu\xe2\x80\x99on le nommait Candide."};
    char *en[] = {"It was the whiteness of the whale that above all things appalled me. But how can I hope to explain myself here; "
                  "and yet, in some dim, random way, explain myself I must, else all these chapters might be naught. \x01Les Mis\xc3\xa9rables\x02 is a novel."};
    char *es[] = {"En un lugar de la Mancha, de cuyo nombre no quiero acordarme, no ha mucho tiempo que viv\xc3\xad" "a un hidalgo de los "
                  "de lanza en astillero, adarga antigua, roc\xc3\xadn flaco y galgo corredor. Una olla de algo m\xc3\xa1s vaca que carnero."};
    char *de[] = {"Als Gregor Samsa eines Morgens aus unruhigen Tr\xc3\xa4umen erwachte, fand er sich in seinem Bett zu einem ungeheueren "
                  "Ungeziefer verwandelt. Er lag auf seinem panzerartig harten R\xc3\xbc" "cken und sah, wenn er den Kopf ein wenig hob, seinen Bauch."};
    char *few[] = {"Chapitre premier"};
    OK(dict_french(fr, 1) == 1);
    OK(dict_french(en, 1) == 0);
    OK(dict_french(es, 1) == 0);
    OK(dict_french(de, 1) == 0);
    OK(dict_french(few, 1) == -1);
    OK(dict_french(NULL, 0) == -1);
}
static int wifi, air, light = 12;
static int gw(void) { return wifi; } static void sw(int v) { wifi = v; }
static int ga(void) { return air; } static void sa(int v) { air = v; }
static int gl(void) { return light; } static void sl(int v) { light = v; }
static void hold(Ui *u, Canvas *c, float x, float y) {
    ui_event(u, (Event){E_HOLD, (int)(x * 2), (int)(y * 2), (int)(x * 2), (int)(y * 2)});
    ui_draw(u, c);
}
static void tap(Ui *u, Canvas *c, float x, float y) {
    ui_event(u, (Event){E_TAP, (int)(x * 2), (int)(y * 2), (int)(x * 2), (int)(y * 2)});
    ui_draw(u, c);
}
static void test_search(void) {
    Book *b = xcalloc(sizeof *b);
    Chapter c = {.title = xstrdup("One")};
    PUSH(c.paras, xstrdup("The law\xe2\x80\x94" "an \x01outlaw\x02 said\xe2\x80\x94has Laws of its own."));
    PUSH(c.paras, xstrdup("\x04" "Lawful, \x01the law\x02!"));
    PUSH(b->chapters, c);
    Hits h = {0};
    book_search(b, "law", &h);
    OK(h.n == 4);
    OK(h.d[0].len == 3 && h.d[1].len == 4 && h.d[2].len == 6 && h.d[3].para == 1);
    OK(!strncmp(b->chapters.d[0].paras.d[h.d[1].para] + h.d[1].off, "Laws", 4));
    OK(!strncmp(b->chapters.d[0].paras.d[1] + h.d[3].off, "law", 3));
    book_search(b, "the law ", &h);
    OK(h.n == 2);
    book_search(b, "zebra", &h);
    OK(h.n == 0);
    free(h.d);
    epub_free(b);
}
static void test_changed(void) {
    static uint8_t a[40 * 30], b[40 * 30];
    Rect r;
    OK(!gfx_changed(a, b, 40, 30, &r));
    b[9 * 40 + 11] = 1; b[17 * 40 + 25] = 1;
    OK(gfx_changed(a, b, 40, 30, &r));
    OK(r.x == 8 && r.y == 8 && r.w == 24 && r.h == 16);
    b[29 * 40 + 39] = 1;                       /* the far corner stays inside the screen */
    OK(gfx_changed(a, b, 40, 30, &r));
    OK(r.x + r.w == 40 && r.y + r.h == 30);
}
/* Walk every screen, including an empty shelf, under the memory checker. */
static int gb(void) { return 14; }
static int gc(void) { return 0; }
static void test_shown(void) {
    OK(!strcmp(lib_shown("The Lord of the Rings, Book 2: The Two Towers"),
           "LOR 02: The Two Towers"));
    OK(!strcmp(lib_shown("The Two Towers (The Lord of the Rings, Book 2)"),
           "LOR 02: The Two Towers"));
    OK(!strcmp(lib_shown("In Search of Lost Time Vol. IV - Sodom and Gomorrah"),
           "SLT 04: Sodom and Gomorrah"));
    OK(!strcmp(lib_shown("A Song of Ice and Fire, Book 1: A Game of Thrones"),
           "SIF 01: A Game of Thrones"));
    OK(!strcmp(lib_shown("Discworld #8 \342\200\223 Guards! Guards!"),
           "DIS 08: Guards! Guards!"));
    OK(!strcmp(lib_shown("Dune, Volume 1. The Desert"),
           "DUN 01: The Desert"));
    OK(!strcmp(lib_shown("Harry Potter, Book 3: Azkaban"),
           "HPO 03: Azkaban"));
    OK(!strcmp(lib_shown("Vol. 3: Alone"),
           "Vol. 03: Alone"));
    OK(!strcmp(lib_shown("Henry IV, Part 1"),
           "Henry IV, Part 1"));
    OK(!strcmp(lib_shown("The Book of Job"),
           "The Book of Job"));
    OK(!strcmp(lib_shown("History, Vol. 2"),
           "History, Vol. 2"));
    OK(!strcmp(lib_shown("The Book I Never Wrote"),
           "The Book I Never Wrote"));
    OK(!strcmp(lib_shown("Catch-22"),
           "Catch-22"));
    OK(!strcmp(lib_shown("Guidebook 2: Rome"),
           "Guidebook 2: Rome"));
}

/* Sections tab, open a section, turn its pages, open a book from it, and go back. */
static void test_section_page(const Config *cfg, Canvas *c) {
    char path[600];
    snprintf(path, sizeof path, "%s/sections.txt", data);
    FILE *f = fopen(path, "w");
    fputs("# Much | Plenty.\nEmma\nPersuasion\nFrankenstein\nMoby Dick\n\n# Bare | Nothing.\n", f);
    fclose(f);
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 180, 670); tap(u, c, 420, 130);
    tap(u, c, 268, 190);                                      /* the heading opens the section */
    ui_event(u, (Event){E_SWIPE, 800, 800, 200, 800}); ui_draw(u, c);
    tap(u, c, 420, 30); tap(u, c, 268, 320);                  /* back to sections, then the empty one */
    tap(u, c, 420, 30); tap(u, c, 268, 190); tap(u, c, 268, 200);   /* and a book from the first */
    ui_free(u);
    remove(path);
}

static bool blank(const Canvas *c, int from, int to) {        /* nothing drawn between two heights */
    for (int i = from * 2 * c->w; i < to * 2 * c->w; i++) if (c->px[i] != 255) return false;
    return true;
}
/* An author's titles stay inside their block, however many and however long they are. */
static void test_many_by_one(const Config *cfg, Canvas *c) {
    Config many = *cfg;
    char dir[600], from[700], to[700], state[600];
    snprintf(dir, sizeof dir, "%s/many", data);
    mkdir(dir, 0755);
    many.books_dir = dir;
    snprintf(from, sizeof from, "%s/emma.epub", books);
    snprintf(state, sizeof state, "%s/state.tsv", data);
    FILE *st = fopen(state, "w");                             /* ten long titles by one author, and four others */
    for (int i = 0; i < 14; i++) {
        snprintf(to, sizeof to, "%s/%d.epub", dir, i);
        FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
        for (int ch; (ch = fgetc(in)) != EOF;) fputc(ch, out);
        fclose(in); fclose(out);
        fprintf(st, "book\t%s\tThe %s Title Number %d of a Long Shelf\t%s %d\t0\t0\t0\t0\t0\t0\t%d\t0\t\n", to,
                i % 2 ? "Considerably Longer and Quite Exhausting" : "Short", i, i < 10 ? "Isaac Asimov" : "Someone Else", i < 10 ? 0 : i, i);
    }
    fclose(st);
    Ui *u = ui_new(&many);
    ui_draw(u, c);
    tap(u, c, 180, 670); tap(u, c, 210, 130);                 /* all books, by author */
    OK(blank(c, 658, 670));                                   /* nothing runs into the footer */
    OK(blank(c, 716, 724));                                   /* nor below it */
    tap(u, c, 268, 190); tap(u, c, 440, 684);                 /* the author's own page, and its second */
    tap(u, c, 440, 40); tap(u, c, 268, 190); tap(u, c, 268, 200);   /* back, in again, and open a book */
    ui_free(u);
    for (int i = 0; i < 14; i++) { snprintf(to, sizeof to, "%s/%d.epub", dir, i); remove(to); }
    rmdir(dir);
    remove(state);
}

/* With books in focus the home page holds only those, and a tap opens one. */
static void test_focus(const Config *cfg, Canvas *c) {
    char path[600];
    snprintf(path, sizeof path, "%s/focus.txt", data);
    FILE *f = fopen(path, "w");
    fputs("Emma\nNo Such Book\nPersuasion\n", f);
    fclose(f);
    Library *l = xcalloc(sizeof *l);
    lib_open(l, data, cfg->asset_dir);
    OK(l->n_focus == 3);
    free(l);
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 450);                                      /* pick up the second, Persuasion: new, */
    ui_draw(u, c); OK(blank(c, 600, 724));                    /* so its title page first */
    tap(u, c, 60, 30); ui_draw(u, c);                         /* put it down again */
    tap(u, c, 268, 450); tap(u, c, 268, 455);                 /* and this time, open it */
    tap(u, c, 268, 30); tap(u, c, 60, 30);                    /* menu, library: it now comes first */
    ui_event(u, (Event){E_HOLD, 536, 300, 536, 300}); ui_draw(u, c);     /* hold the first: take it out */
    tap(u, c, 268, 506); tap(u, c, 268, 100);              /* out of focus, and past the goodbye */
    char line[256];
    f = fopen(path, "r");
    OK(f && fgets(line, sizeof line, f) && !strcmp(line, "Emma\n"));
    OK(!fgets(line, sizeof line, f));
    fclose(f);
    tap(u, c, 268, 360);                                      /* the one left opens with a tap */
    ui_free(u);
    remove(path);
}

/* With nothing in focus the home page asks for books: tap them in the list, or find one by name. */
static int focus_count(const Config *cfg) {
    Library *l = xcalloc(sizeof *l);
    lib_open(l, data, cfg->asset_dir);
    int n = l->n_focus;
    free(l);
    return n;
}
static void test_choose(const Config *cfg, Canvas *c) {
    char path[600];
    snprintf(path, sizeof path, "%s/focus.txt", data);
    remove(path);
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 90, 530);                                       /* Choose a book */
    tap(u, c, 200, 222); OK(focus_count(cfg) == 1);           /* a tap takes the first */
    tap(u, c, 200, 222); OK(focus_count(cfg) == 0);           /* and another lets it go */
    tap(u, c, 100, 152);                                      /* Find a title */
    tap(u, c, 60, 35);                                        /* Back, to the list */
    tap(u, c, 100, 152); tap(u, c, 138, 537);                 /* find "e" */
    tap(u, c, 440, 700); tap(u, c, 200, 220); OK(focus_count(cfg) == 1);
    tap(u, c, 268, 684);                                       /* Done */
    tap(u, c, 268, 436); tap(u, c, 200, 274); OK(focus_count(cfg) == 2);   /* add another */
    tap(u, c, 268, 684);
    ui_event(u, (Event){E_HOLD, 536, 300, 536, 300}); ui_draw(u, c);       /* hold one: it is finished */
    tap(u, c, 268, 420); OK(focus_count(cfg) == 1);
    Library *l = xcalloc(sizeof *l);
    lib_open(l, data, cfg->asset_dir);
    int done = 0;
    for (int i = 0; i < l->books.n; i++) done += lib_stage(&l->books.d[i], time(NULL)) == ST_FINISHED;
    OK(done == 1);
    free(l);
    tap(u, c, 268, 100);                                      /* carry on */
    ui_free(u);
    remove(path);
}

/* The device page is a tap on the top away from the library too, and leads back there. */
static void test_library_device(const Config *cfg, Canvas *c) {
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);                   /* bar, device: no book is open */
    hold(u, c, 100, 250);                                      /* Wi-Fi */
    ui_work(u); ui_draw(u, c);
    tap(u, c, 450, 122); OK(air == 1);                        /* "off" */
    tap(u, c, 396, 122); OK(air == 0);                        /* "on" */
    ui_work(u); ui_draw(u, c);
    tap(u, c, 60, 30);                                        /* Back, to Device */
    tap(u, c, 400, 80);                                       /* anywhere on top, to the library */
    tap(u, c, 268, 30); tap(u, c, 268, 400);                  /* bar, and away again */
    tap(u, c, 268, 668 - 8);
    ui_free(u);
}

static long no_room(void) { return 1 << 20; }
static int asked_to_stop;
static bool stop_now(void) { asked_to_stop++; return true; }
static void test_long_book_and_cancel(Config *cfg, Canvas *c) {
    cfg->big_book = 1;
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);                   /* bar, Device */
    tap(u, c, 330, 460);                                      /* look for a newer one */
    OK(ui_update_wanted(u));
    ui_draw(u, c);
    tap(u, c, 268, 684); OK(ui_update_cancelled(u));
    ui_update_done(u, false); ui_draw(u, c);
    OK(!ui_restart(u));
    ui_free(u);
    cfg->stop = stop_now;                                     /* cancel a long book on its way */
    u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 200, 672); tap(u, c, 268, 200);
    OK(ui_busy(u)); ui_work(u); ui_draw(u, c);
    OK(asked_to_stop == 1);
    tap(u, c, 268, 200); OK(ui_busy(u));                      /* still on the list, to pick again */
    ui_free(u);
    cfg->stop = NULL;
    cfg->big_book = 0;
    cfg->memory = no_room;                                    /* no room: said, not crashed */
    u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 200, 672); tap(u, c, 268, 200);
    OK(!blank(c, 320, 440) && !ui_busy(u));
    tap(u, c, 268, 684); OK(ui_restart(u));
    ui_free(u);
    cfg->memory = NULL;
}

static char asked[128];
static int nets(Network *out, int max) {
    return wifi_parse("Hash Index: 0\n\tbssid = \"00:00:00:00:00:00\"\n\tessid = \"Home, sweet\"\n\tsecured = \"yes\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"WPA2 PSK\"\n\nHash Index: 1\n\tbssid = \"00:00:00:00:00:01\"\n\tessid = \"Cafe\"\n\tsecured = \"no\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"NONE\"\n\nHash Index: 2\n\tbssid = \"00:00:00:00:00:02\"\n\tessid = \"\"\n\tsecured = \"yes\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"WPA2 PSK\"\n\nHash Index: 3\n\tbssid = \"00:00:00:00:00:03\"\n\tessid = \"Cafe\"\n\tsecured = \"no\"\n\tknown = \"yes\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"NONE\"\n\n", out, max);
}
static int join_net(const char *ssid, const char *pass) { snprintf(asked, sizeof asked, "%s|%s", ssid, pass); return 0; }
static void test_wifi(const Config *cfg, Canvas *c) {
    Network n[4];
    OK(nets(n, 4) == 2);
    OK(!strcmp(n[0].ssid, "Home, sweet") && n[0].secured && !n[0].known);
    OK(!strcmp(n[1].ssid, "Cafe") && !n[1].secured && n[1].known);
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);
    hold(u, c, 100, 250); OK(ui_busy(u)); ui_work(u); ui_draw(u, c);
    tap(u, c, 100, 226);                                        /* the locked one */
    for (int i = 0; i < 8; i++) tap(u, c, 34, 500);             /* q */
    tap(u, c, 470, 690); OK(ui_busy(u)); ui_work(u);
    OK(!strcmp(asked, "Home, sweet|qqqqqqqq"));
    ui_draw(u, c);
    tap(u, c, 450, 122);                                        /* off */
    OK(cfg->dev.airplane() && !ui_busy(u));
    ui_draw(u, c);
    tap(u, c, 396, 122);                                        /* and on again: it looks round */
    OK(!cfg->dev.airplane() && ui_busy(u)); ui_work(u);
    ui_free(u);
}

/* The author is one person, said the way a reader would say it. */
/* Sync: the screen follows what its server says, and after a change it starts afresh without writing. */
static void test_sync(const Config *cfg, Canvas *c) {
    Ui *u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);
    OK(!ui_syncing(u));
    hold(u, c, 100, 322); OK(ui_syncing(u));
    ui_sync_line(u, "code 123456"); ui_sync_line(u, "connected"); ui_draw(u, c);
    tap(u, c, 268, 684); OK(!ui_syncing(u) && !ui_quit(u));    /* nothing changed: back to Device */
    ui_draw(u, c);
    hold(u, c, 100, 322);
    ui_sync_line(u, "code 123456"); ui_sync_line(u, "address 10.0.0.2"); ui_draw(u, c);
    OK(!blank(c, 300, 410));                                  /* the code is there every time */
    ui_sync_line(u, "changed"); ui_draw(u, c);
    char path[1200];
    snprintf(path, sizeof path, "%s/retitled.txt", cfg->data_dir);
    FILE *f = fopen(path, "w"); fputs("nothing.epub\n", f); fclose(f);
    tap(u, c, 268, 684); OK(ui_quit(u) && ui_restart(u));
    ui_free(u);
    OK(!access(path, F_OK));                                  /* left for the next start to read */
    /* finished on its own screen: taken in by itself, and back to that screen */
    u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);
    hold(u, c, 100, 322);
    ui_sync_line(u, "connected"); ui_sync_line(u, "changed"); OK(!ui_quit(u));
    ui_sync_line(u, "settled"); OK(ui_quit(u) && ui_restart(u));
    ui_free(u);
    u = ui_new(cfg);
    OK(ui_syncing(u) && ui_sync_screen(u));
    ui_free(u);
    /* tapped, the row switches sync on; it then runs from anywhere and never interrupts a book */
    u = ui_new(cfg);
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);
    tap(u, c, 100, 322);
    OK(ui_syncing(u) && ui_sync_always(u) && !ui_sync_screen(u));
    tap(u, c, 100, 250); OK(cfg->dev.airplane() && !ui_syncing(u));
    tap(u, c, 100, 250); OK(!cfg->dev.airplane() && ui_syncing(u));
    tap(u, c, 60, 30);                                        /* Back to the library */
    ui_sync_line(u, "changed"); OK(!ui_quit(u));
    ui_sync_line(u, "settled"); OK(ui_quit(u) && ui_restart(u));
    ui_free(u);
    u = ui_new(cfg);                                          /* it is remembered */
    OK(ui_sync_always(u));
    ui_draw(u, c);
    tap(u, c, 268, 30); tap(u, c, 440, 30);
    tap(u, c, 100, 322);
    OK(!ui_syncing(u));
    ui_free(u);
}

static void test_main_author(void) {
    static const char *t[][3] = {
        {"Jane Austen", "Emma", "Jane Austen"},
        {"Jung, C. G.", "Aion", "C. G. Jung"},
        {"Jung, C. G., Hull, R. F.C., Adler, Gerhard", "Aion", "C. G. Jung"},
        {"Read, Herbert, Jung, C. G., Hull, R. F.C.", "The Collected Works of C. G. Jung", "C. G. Jung"},
        {"Le Guin, Ursula K.", "Tehanu", "Ursula K. Le Guin"},
        {"Neil Gaiman, Terry Pratchett", "Good Omens", "Neil Gaiman"},
        {"Kurt Vonnegut, Jr.", "Cat's Cradle", "Kurt Vonnegut"},
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        char out[96];
        lib_main_author(t[i][0], t[i][1], NULL, out, sizeof out);
        OK(!strcmp(out, t[i][2]));
    }
}

/* ---- counting pages after a book opens ---- */
static Config count_cfg;
static char count_books[700], count_data[700], count_book[800];
/* A library of one book and a fresh memory; chapter < 0 means never opened. */
static void count_setup(const Config *cfg, const char *name, int chapter) {
    char cmd[2000];
    snprintf(count_books, sizeof count_books, "%s/count-books", data);
    snprintf(count_data, sizeof count_data, "%s/count-data", data);
    snprintf(count_book, sizeof count_book, "%s/%s", count_books, name);
    snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s' && mkdir -p '%s' '%s' && cp '%s' '%s'",
             count_books, count_data, count_books, count_data, book(name), count_book);
    OK(!system(cmd));
    char path[800];                                          /* in focus, so home is its title page */
    snprintf(path, sizeof path, "%s/focus.txt", count_data);
    write_file(path, "T\n");
    snprintf(path, sizeof path, "%s/state.tsv", count_data);
    FILE *f = fopen(path, "w"); OK(f);
    fprintf(f, "book\t%s\tT\tA\t%d\t0\t0\t0\t0\t0\t0\t%d\t\n", count_book, chapter < 0 ? 0 : chapter, chapter >= 0);
    fclose(f);
    count_cfg = *cfg; count_cfg.books_dir = count_books; count_cfg.data_dir = count_data;
}
typedef struct { int page, pages, finishes, chapter, para, off; } Progress;
static Progress progress(const Config *cfg) {
    Library l; lib_open(&l, count_data, cfg->asset_dir);
    OK(l.books.n == 1);
    LBook *b = &l.books.d[0];
    return (Progress){b->page, b->pages, b->finishes, b->chapter, b->para, b->off};
}
/* pages in the chapters before `upto`; upto < 0: in all of them */
static int expected_pages(int upto) {
    Style st = {44, 68, 832, 61, 18, 10, (int)((2 * 68 + 0.65f * 44) / 0.65f), 340 / 68 + 1, 44 * 16 / 19, 68 * 23 / 28, 0};
    Book *b = epub_open(count_book, false); OK(b);
    int n = 0;
    for (int i = 0; i < b->chapters.n && (upto < 0 || i < upto); i++) {
        Layout l; layout_chapter(&b->chapters.d[i], &st, &l); n += l.pages.n; layout_free(&l);
    }
    epub_free(b);
    return n;
}
static Ui *count_open(Canvas *c) {
    Ui *u = ui_new(&count_cfg); OK(u);
    ui_draw(u, c);
    tap(u, c, 268, 100);
    return u;
}
static void count_all(Ui *u) { for (int i = 0; ui_counting(u); i++) { OK(i < 100); ui_count_step(u); } }
static char *highlighted(Ui *u, Canvas *c) {
    ui_event(u, (Event){E_HOLD, 800, 900, 200, 900});       /* held, then drawn across the line */
    ui_draw(u, c);
    char path[800];
    snprintf(path, sizeof path, "%s/highlights.txt", count_data);
    return read_file(path, NULL);
}
static void test_place(void) {
    LBook b = {0}; char out[40];
    lib_place(&b, ", ", out, sizeof out); OK(!*out);          /* not yet counted: no "page 0" */
    b.page = 12;
    lib_place(&b, ", ", out, sizeof out); OK(!strcmp(out, ", page 12"));
}
static int stop_after;
static bool stop_later(void) { return --stop_after < 0; }
/* A new book has a title page, which gives its length: counted before it shows. */
static void test_counting_new(const Config *cfg, Canvas *c) {
    count_setup(cfg, "moby.epub", -1);
    Ui *u = count_open(c);
    OK(!ui_counting(u) && progress(cfg).pages == 0);          /* counted, not yet begun */
    ui_free(u);

    count_setup(cfg, "moby.epub", -1);                        /* Cancel while it is being counted */
    count_cfg.big_book = 1; count_cfg.stop = stop_later; stop_after = 2;
    u = count_open(c);
    OK(ui_busy(u));
    ui_work(u); ui_draw(u, c);
    OK(stop_after < 0 && !ui_counting(u));
    char cmd[900];
    snprintf(cmd, sizeof cmd, "test ! -e '%s/counts'", count_data);
    OK(!system(cmd));                                         /* it was left unfinished */
    ui_free(u);
}
static void test_counting(const Config *cfg, Canvas *c) {
    size_t size = (size_t)c->w * c->h;
    uint8_t *before = xrealloc(NULL, size);

    count_setup(cfg, "moby.epub", 2);
    Ui *u = count_open(c);
    OK(ui_counting(u) && progress(cfg).pages == 0);
    memcpy(before, c->px, size);
    count_all(u);
    OK(progress(cfg).pages == expected_pages(-1));
    OK(progress(cfg).page == 1 + expected_pages(2));
    ui_draw(u, c);
    OK(memcmp(before, c->px, size));                          /* page number and edges */
    ui_free(u);

    /* another text size: progress is left alone until counted, the position is not */
    Progress was = progress(cfg);
    char path[800];
    snprintf(path, sizeof path, "%s/size.txt", count_data);
    write_file(path, "28\n");
    u = count_open(c);
    tap(u, c, 400, 400);
    OK(ui_counting(u));
    Progress now = progress(cfg);
    OK(now.pages == was.pages && now.page == was.page && now.finishes == was.finishes);
    OK(now.chapter != was.chapter || now.para != was.para || now.off != was.off);
    ui_free(u);

    count_setup(cfg, "moby.epub", 2);
    u = count_open(c);
    tap(u, c, 268, 30); tap(u, c, 268, 30);                   /* menu, contents */
    OK(!ui_counting(u));
    tap(u, c, 268, 668); tap(u, c, 40, 530); tap(u, c, 200, 700); tap(u, c, 440, 700);   /* search for q */
    OK(!ui_counting(u));
    ui_free(u);

    count_setup(cfg, "moby.epub", 2);
    u = count_open(c);
    count_all(u); ui_draw(u, c);
    char *full = highlighted(u, c);
    ui_free(u);
    count_setup(cfg, "moby.epub", 2);
    u = count_open(c);
    OK(ui_counting(u));
    char *early = highlighted(u, c);
    OK(full && early && strstr(full, ", page ") && !strcmp(full, early) && !ui_counting(u));
    ui_free(u);
    free(full); free(early);

    count_setup(cfg, "moby.epub", 2);                         /* counted once, then remembered */
    u = count_open(c); count_all(u); ui_free(u);
    was = progress(cfg);
    u = count_open(c);
    OK(!ui_counting(u) && progress(cfg).pages == was.pages);
    ui_free(u);
    snprintf(path, sizeof path, "%s/size.txt", count_data);
    write_file(path, "28\n");
    u = count_open(c);
    OK(ui_counting(u));
    ui_free(u);

    count_setup(cfg, "moby.epub", 2);                         /* marked finished while counting */
    u = count_open(c);
    tap(u, c, 268, 30); tap(u, c, 60, 30);                    /* menu, library */
    hold(u, c, 268, 100); tap(u, c, 268, 420);                /* the book: I have finished it */
    count_all(u);
    Progress done = progress(cfg);
    OK(done.pages > 1 && done.page == done.pages && done.finishes == 1);
    ui_free(u);

    count_setup(cfg, "moby.epub", 2);                         /* replaced while counting */
    u = count_open(c);
    FILE *f = fopen(count_book, "ab"); OK(f); fputc(0, f); fclose(f);
    count_all(u); ui_free(u);
    u = count_open(c);
    OK(ui_counting(u));
    ui_free(u);

    count_setup(cfg, "frankenstein.epub", 0);                 /* one chapter: nothing left to count */
    u = count_open(c);
    OK(!ui_counting(u) && progress(cfg).pages > 0);
    ui_free(u);
    free(before);
}
static void test_ui(const char *assets) {
    Canvas c = {1072, 1448, xrealloc(NULL, 1072 * 1448)};
    Config cfg = {assets, data, "/nonexistent", {gw, sw, ga, sa, gl, sl, gb, gc, nets, join_net}, c.w, c.h, 0, 0, 0};
    char path[600];
    snprintf(path, sizeof path, "%s/state.tsv", data); remove(path);
    Ui *u = ui_new(&cfg);
    ui_draw(u, &c);
    tap(u, &c, 180, 670); tap(u, &c, 210, 130); tap(u, &c, 310, 130); tap(u, &c, 420, 130);
    ui_free(u);
    cfg.books_dir = books;
    test_focus(&cfg, &c);
    remove(path);
    test_choose(&cfg, &c);
    remove(path);
    test_library_device(&cfg, &c);
    test_main_author();
    test_place();
    remove(path);
    test_section_page(&cfg, &c);
    test_wifi(&cfg, &c);
    test_long_book_and_cancel(&cfg, &c);
    test_sync(&cfg, &c);
    test_many_by_one(&cfg, &c);
    test_counting_new(&cfg, &c);
    test_counting(&cfg, &c);
    remove(path);
    u = ui_new(&cfg);
    ui_draw(u, &c);
    tap(u, &c, 268, 100);                                     /* open the first book */
    tap(u, &c, 268, 455);                                     /* past its title page */
    for (int i = 0; i < 80; i++) tap(u, &c, 400, 400);        /* past the last page */
    for (int i = 0; i < 80; i++) tap(u, &c, 50, 400);         /* and back past the first */
    ui_event(u, (Event){E_HOLD, 400, 800, 400, 800}); ui_draw(u, &c);
    tap(u, &c, 60, 30);
    tap(u, &c, 268, 30); tap(u, &c, 268, 30); tap(u, &c, 268, 668);   /* menu, contents, search */
    tap(u, &c, 40, 530); tap(u, &c, 200, 700); tap(u, &c, 440, 700);  /* type q, search */
    tap(u, &c, 60, 40);                                       /* back to search, within the book */
    tap(u, &c, 242, 537); tap(u, &c, 440, 700);               /* a letter with places: any passage, then more, then open one */
    tap(u, &c, 268, 690); tap(u, &c, 268, 236);
    tap(u, &c, 90, 675);                                     /* the chooser: Done */
    tap(u, &c, 268, 30); tap(u, &c, 268, 30); tap(u, &c, 268, 668);   /* menu, contents, search */
    tap(u, &c, 60, 40); tap(u, &c, 268, 60);                  /* contents, back to the page */
    tap(u, &c, 268, 30); tap(u, &c, 60, 30);                  /* menu, library */
    tap(u, &c, 180, 670); tap(u, &c, 200, 130); tap(u, &c, 300, 130); tap(u, &c, 60, 40);
    tap(u, &c, 268, 100); tap(u, &c, 268, 455);                  /* another, past its title page if new */
    tap(u, &c, 268, 30); tap(u, &c, 440, 30);                     /* menu, device */
    hold(u, &c, 100, 250); ui_work(u); ui_draw(u, &c);         /* Wi-Fi */
    tap(u, &c, 450, 122); OK(air == 1);
    tap(u, &c, 396, 122); OK(air == 0);
    ui_work(u); ui_draw(u, &c);
    tap(u, &c, 60, 30);                                       /* Back, to Device */
    ui_event(u, (Event){E_SWIPE, 952, 1372, 536, 1372}); OK(light == 24);
    ui_event(u, (Event){E_SLEEP, 0, 0, 0, 0}); ui_draw(u, &c);
    ui_event(u, (Event){E_WAKE, 0, 0, 0, 0}); ui_draw(u, &c);
    tap(u, &c, 60, 30);                                       /* Back */
    ui_free(u);
    free(c.px);
}
int main(int argc, char **argv) {
    assert(argc == 4);
    snprintf(books, sizeof books, "%s", argv[2]);
    snprintf(data, sizeof data, "%s", argv[3]);
    mkdir(data, 0755);
    char fonts[600];
    snprintf(fonts, sizeof fonts, "%s/fonts", argv[1]);
    OK(!text_init(fonts));
    OK(!hyph_load("assets/hyph_en_US.dic"));
    test_shown();
    test_epub();
    test_parts();
    test_structure();
    test_counts();
    test_hyphenation();
    test_layout();
    test_giant_chapter();
    test_start();
    test_notes();
    test_library();
    test_dictionary();
    test_littre();
    test_french_text();
    test_search();
    test_changed();
    test_ui(argv[1]);
    printf("all %d checks passed\n", checks);
    return 0;
}
