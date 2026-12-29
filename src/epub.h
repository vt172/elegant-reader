#pragma once
#include "util.h"
/* A paragraph is UTF-8 text; bytes 0x01 and 0x02 switch italics on and off.
   A first byte of PARA_HEAD or PARA_QUOTE says it is a subheading or an epigraph. */
#define PARA_HEAD 0x03
#define PARA_QUOTE 0x04
/* A first byte of PARA_IMAGE is a picture, the text after it its caption. NOTE_OPEN and NOTE_CLOSE
   stand round a footnote's mark. No byte up to PARA_MARKS is ever part of the words. */
#define PARA_IMAGE 0x05
#define NOTE_OPEN 0x06
#define NOTE_CLOSE 0x07
#define PARA_MARKS 0x07
typedef struct { char *name; int w, h, para; } Picture;       /* a member of the EPUB, its size in pixels */
typedef struct { char *mark; VEC(char *) paras; } Note;
typedef struct {
    char *title;                 /* from the table of contents, may be "" */
    VEC(char *) paras;
    VEC(Picture) pics;
    VEC(Note) notes;             /* in the order their marks appear */
    int part;                    /* 1 + the index in Book.parts of the part it belongs to; 0 for none */
    bool opens;                  /* it is that part's own first page */
    bool cont;                   /* it carries on from the chapter before: one too long to hold at once */
} Chapter;
typedef struct {
    char *title, *author;
    char *lang;                  /* as the book declares it, or NULL */
    VEC(Chapter) chapters;
    VEC(char *) parts;           /* headings the table of contents nests chapters under */
    int start;                   /* where a new reader begins: past the front matter */
} Book;
Book *epub_open(const char *path, bool metadata_only);
void epub_free(Book *b);
