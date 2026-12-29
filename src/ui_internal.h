#pragma once
/* What the parts of the interface share. Nothing outside src/ui*.c includes this. */
#include "ui.h"
#include "zip.h"
#include "image.h"
#include "counts.h"
#include "library.h"
#include "layout.h"
#include "dict.h"
#include "hyph.h"
#include "search.h"
#include <ctype.h>
#include <time.h>
#include <unistd.h>

#define INK 0x11
#define SOFT 0x77
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

typedef enum { S_HOME, S_ALL, S_SEARCH, S_FOUND, S_READ, S_MENU, S_CONTENTS, S_DEVICE, S_DICT, S_PASSAGES, S_SLEEP, S_SECTION, S_PICK, S_CHOOSE, S_FAREWELL, S_UPDATE, S_WIFI, S_JOIN, S_SYNC, S_TITLE, S_PLATE, S_NOTES, S_HEAVY, S_COUNT } Screen;
typedef enum { V_RECENT, V_AUTHOR, V_TITLE, V_SECTION } View;
typedef enum {
    A_NONE, A_HOME, A_ALL, A_VIEW, A_SEARCH, A_KEY, A_DELETE, A_GO, A_OPEN, A_CLOSE, A_MENU_HIDE,
    A_CONTENTS, A_DEVICE, A_CHAPTER, A_BACK, A_MORE, A_RADIO, A_DARK,
    A_SEARCH_BOOK, A_PASSAGE, A_SECTION, A_SECTIONS, A_FOCUS, A_UNPICK, A_AUTHOR, A_BAR_HIDE, A_CHOOSE, A_TAKE, A_FIND, A_FINISH,
    A_UPDATE, A_RESTART, A_CANCEL, A_BEGIN, A_PLATE, A_NOTES,
    A_WIFI, A_LOOK, A_NETWORK, A_TYPE, A_ERASE, A_LAYER, A_JOIN,
    A_SYNC, A_SYNC_DONE
} Action;
typedef struct { float x, y, w, h; Action a; int arg; } Button;

typedef struct { int at, len; Face face; } DictLine;   /* a line of the entry on show */
struct Ui {
    Config cfg;
    Library lib;
    float s;                               /* mockup units to pixels */
    Canvas *c;
    Screen screen, back;
    View view;
    int view_page, found_page, contents_page, contents_pages, dict_page, section, section_page, pick;
    int author;                            /* on the section page: a book by the author shown instead, or -1 */
    Screen from;                           /* where a held book was held */
    VEC(Button) buttons;
    bool quit, dark;
    bool bar;                              /* the top bar, over a library page */
    bool choosing;                         /* search finds a book for focus, not to open */
    int reveal;                            /* a book the chooser should turn to, or -1 */
    bool finished;                         /* which goodbye: read to the end, or let go */
    Screen under;                          /* where the device page was opened from */
    Screen picked_from;                    /* where a new book was picked up */
    char query[64];
    char update_lines[6][128];
    bool cancel, installing;               /* asked to stop; too late to */
    int opening;                           /* a long book on its way */
    bool loading;
    int nupdate, updating;                 /* updating: 1 wanted, 2 running, 3 nothing changed, 4 installed */
    bool restart;
    Network nets[12];
    int nnets, net, layer;                 /* net: the one being joined; layer: of the keys */
    char pass[64];
    int work;                              /* 1: look round, 2: join, 3: open a long book */
    bool refused;
    char sync_code[8], sync_address[40];
    bool sync_met, sync_over;
    bool contents_find;                    /* Contents has yet to turn to the right page */
    bool arrived;                          /* we have just started again to take in what the computer brought */
    bool stale, settled;                   /* the computer changed the files; settled: and has finished */
    bool sync_on, air;                     /* sync stays open while reading; air: Wi-Fi is off */
    char version[48];                      /* "0.9 Ishiguro", from the VERSION file beside the assets */
    bool in_book;                          /* the search is for words in the open book */
    Hits hits;
    VEC(int) hit_pages;                    /* the book page of each hit */
    int passage_page;
    /* the open book */
    int cur;                               /* index in lib.books, -1 none */
    Book *book;
    Style style;
    Layout lay;
    int lay_chapter, page;                 /* page within the chapter */
    int plate, leaf, heavy;                /* the picture looked at, the leaf of notes, the book too large */
    VEC(int) chapter_pages;                /* -1: not yet counted */
    int uncounted;
    CountsKey key;                         /* the open book's, as it was read */
    time_t page_shown;
    double chapter_seconds;
    /* dictionary */
    Entry entry;
    int dict_pages;
    VEC(DictLine) dict_lines;
};
static inline bool d_air(const Ui *u) { return u->cfg.dev.airplane() != 0; }
static inline void save(Ui *u) { u->lib.keep_retitled = u->stale; lib_save(&u->lib); }

/* ---------------- drawing helpers, in mockup units ---------------- */
typedef enum { LEFT, CENTER, RIGHT } Align;
/* The footer, likewise. One baseline: what this page does stands in the middle; where you are in it
   on the left, and "more" on the right. */
#define FOOT 664
#define TRACK_X 122          /* the brightness line, between its two words */
#define TRACK_W 278
#define TRACK_Y (FOOT + 22)

/* ---- drawing: ui_draw.c ---- */
float tw(Ui *u, Face f, float size, const char *s, float track);
float T(Ui *u, float x, float y, float w, Face f, float size, float lh, Align al, float track, const char *s);
void box(Ui *u, float x, float y, float w, float h, uint8_t grey);
void btn(Ui *u, float x, float y, float w, float h, Action a, int arg);
void way(Ui *u, Align side, const char *word, Action a, int arg);
void deed(Ui *u, const char *word, Action a, int arg);
void turning(Ui *u, int page, int pages);
void upper(char *d, size_t n, const char *s);
const char *fit(Ui *u, Face f, float size, float track, const char *s, float max);
void edges(Ui *u, float read);
const char *number_word(int n);
int wrap(Ui *u, const char *s, Face f, float size, float track, float max, char lines[][200], int most);
int title_lines(Ui *u, const char *s, Face f, float size, float max, char lines[][200], int most);

/* ---- the open book: ui_book.c ---- */
LBook *current(Ui *u);
void split_title(const char *title, char *num, size_t nn, const char **rest);
void load_layout(Ui *u, int chapter);
int total_pages(Ui *u);
int global_page(Ui *u);
float fraction(Ui *u);
int plain(const char *s, int start, int len, char *out, int max);
void remember(Ui *u);
void clock_page(Ui *u, bool count_words);
void finish_count(Ui *u);
bool long_book(Ui *u, int index);
bool open_book(Ui *u, int index);
Refresh turn(Ui *u, int dir);
void find_passages(Ui *u);

/* ---- reading screens: ui_read.c ---- */
void draw_plate(Ui *u);
void draw_leaf(Ui *u);
float page_top(Ui *u);
void draw_page(Ui *u, bool folio);
void draw_menu(Ui *u);
void draw_contents(Ui *u);
void draw_title(Ui *u);
void draw_heavy(Ui *u);
void draw_opening(Ui *u);

/* ---- words: ui_words.c ---- */
int dict_break(Ui *u);
void draw_dict(Ui *u);
bool french(const Ui *u);
int word_at(Ui *u, int x, int y, char *out, int max);
void highlight(Ui *u, int from, int to);

/* ---- library screens: ui_library.c ---- */
int focused(Ui *u, const char **titles);
int in_focus(const char **titles, int n, const char *title);
void draw_home(Ui *u);
int clamp_page(int *page, int pages);
void draw_all(Ui *u);
void draw_section(Ui *u);
void draw_choose(Ui *u);
void draw_pick(Ui *u);
void draw_farewell(Ui *u);
void draw_search(Ui *u);
void draw_found(Ui *u);
int passage_screens(Ui *u, int page, bool draw, int *after);
void draw_passages(Ui *u);
void draw_sleep(Ui *u);

/* ---- the device: ui_device.c ---- */
void draw_wifi(Ui *u);
void draw_join(Ui *u);
void set_sync(Ui *u, bool on);
void draw_sync(Ui *u);
void ui_update_line(Ui *u, const char *line);
void draw_update(Ui *u);
void draw_device(Ui *u);

/* ---- events: ui.c ---- */
void begin_again(Ui *u);
