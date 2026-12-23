#pragma once
#include "epub.h"
/* Words inside one book. A match starts at the start of a word and runs to the end of one,
   so "law" finds "laws" but not "outlaw". Letter case is ignored. */
typedef struct {
    int ch, para, off;           /* where it is: chapter, paragraph, byte of the paragraph */
    int at, len;                 /* the same words in para_plain() of that paragraph */
} Hit;
typedef VEC(Hit) Hits;
/* The paragraph without its italic and kind marks; if map is given it receives, for each byte
   of the result, its byte in the original. Both are the caller's to free. */
char *para_plain(const char *para, int **map);
void book_search(const Book *b, const char *query, Hits *out);
