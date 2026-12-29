/* A book's pages per chapter, kept in <data>/counts so that reopening need not count them again. */
#pragma once
#include "layout.h"
#define COUNTS_FORMAT 1   /* raise when layout changes */
typedef struct {
    const char *data_dir, *book_path, *version;
    const Style *style;
    long long size, mtime;               /* of the book file, as it was when read */
} CountsKey;
bool counts_stamp(CountsKey *k);         /* fills size and mtime from the file */
bool counts_load(const CountsKey *k, int *pages, int chapters);   /* false: count again */
void counts_save(const CountsKey *k, const int *pages, int chapters);
