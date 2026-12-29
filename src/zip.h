#pragma once
#include "util.h"
typedef struct Zip Zip;
Zip *zip_open(const char *path);
void zip_close(Zip *z);
char *zip_read(Zip *z, const char *name, size_t *len);  /* NUL-terminated copy, or NULL */
long zip_weight(const Zip *z);                           /* bytes of pages it holds, unpacked */
