#pragma once
#include "util.h"
/* A paragraph is UTF-8 text; bytes 0x01 and 0x02 switch italics on and off.
   A first byte of PARA_HEAD or PARA_QUOTE says it is a subheading or an epigraph. */
#define PARA_HEAD 0x03
#define PARA_QUOTE 0x04
typedef struct {
    char *title;                 /* from the table of contents, may be "" */
    VEC(char *) paras;
} Chapter;
typedef struct {
    char *title, *author;
    VEC(Chapter) chapters;
    int start;                   /* where a new reader begins: past the front matter */
} Book;
Book *epub_open(const char *path, bool metadata_only);
void epub_free(Book *b);
