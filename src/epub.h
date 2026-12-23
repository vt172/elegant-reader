#pragma once
#include "util.h"
/* A paragraph is UTF-8 text; bytes 0x01 and 0x02 switch italics on and off. */
typedef struct {
    char *title;                 /* from the table of contents, may be "" */
    VEC(char *) paras;
} Chapter;
typedef struct {
    char *title, *author;
    VEC(Chapter) chapters;
} Book;
Book *epub_open(const char *path, bool metadata_only);
void epub_free(Book *b);
