#pragma once
#include "util.h"
#include <time.h>
#define STAGES 8
#define LINES_PER_STAGE 25
typedef enum { ST_NOT_STARTED, ST_BEGUN, ST_THIRD, ST_HALF, ST_NEARLY, ST_FINISHED, ST_AGAIN, ST_ASIDE } Stage;
typedef struct {
    char *path, *title, *author;
    char *by;                        /* the main author, as a reader would say it */
    int chapter, para, off;          /* reading position */
    int page, pages;                 /* 1-based page, 0 until first opened */
    int finishes, deal;              /* times finished; which set of stock lines */
    long opened;                     /* last read, seconds since 1970 */
    char *quote;                     /* the line where you stopped */
    bool present;
} LBook;
typedef struct { char *name, *line; VEC(char *) titles; } Section;
typedef struct {
    VEC(LBook) books;
    VEC(Section) sections;
    char *focus[4]; int n_focus;          /* the books the home page is given over to */
    char focus_path[1024];
    struct { char *name, *line; } authors[128]; int n_authors;
    char *stock[STAGES][LINES_PER_STAGE];
    int next_deal;
    double words_read, seconds_read;
    char state_path[1024], retitled_path[1024];
    bool keep_retitled;      /* the computer has been in: its new names are for the next start to read */
} Library;
void lib_open(Library *l, const char *data_dir, const char *asset_dir);
void lib_set_focus(Library *l, const char *const *titles, int n);   /* four at most; saved at once */
void lib_scan(Library *l, const char *books_dir);   /* adds new .epub files */
void lib_save(const Library *l);   /* also clears the list of renamed books */
Stage lib_stage(const LBook *b, long now);
const char *lib_status(const LBook *b, long now);   /* plain words */
const char *lib_line(const Library *l, const LBook *b, long now);
int lib_wpm(const Library *l);
/* "<before>page N", or nothing while the page is not yet known. */
void lib_place(const LBook *b, const char *before, char *out, size_t max);
/* "The Lord of the Rings, Book 2: The Two Towers" is shown as "LOR 02: The Two Towers".
   Only for drawing: the full title is still what a book is known and sorted by. */
const char *lib_shown(const char *title);
void lib_main_author(const char *author, const char *title, const Library *l, char *out, size_t max);
const char *lib_author_line(const Library *l, const char *author);  /* custom line or NULL */
