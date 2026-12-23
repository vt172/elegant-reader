/* A stand-in for libmtp backed by the folder in $FAKE_KINDLE, to check the ctypes calls against the real header. */
#include <libmtp.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char *paths[4096];
static int n_paths = 1;
static LIBMTP_devicestorage_t storage = {.id = 0x10001, .FreeSpaceInBytes = 123456789};
static LIBMTP_mtpdevice_t device;

static uint32_t id_of(const char *p) {
    for (int i = 1; i < n_paths; i++) if (!strcmp(paths[i], p)) return i;
    paths[n_paths] = strdup(p);
    return n_paths++;
}
static const char *path_of(uint32_t id) {
    return id == 0 || id == LIBMTP_FILES_AND_FOLDERS_ROOT ? getenv("FAKE_KINDLE") : paths[id];
}
static int copy(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
    if (!b) return -1;
    for (int c; (c = fgetc(a)) != EOF;) fputc(c, b);
    fclose(a); fclose(b);
    return 0;
}
void LIBMTP_Init(void) {}
LIBMTP_error_number_t LIBMTP_Detect_Raw_Devices(LIBMTP_raw_device_t **r, int *n) {
    *r = calloc(1, sizeof **r); *n = 1; return LIBMTP_ERROR_NONE;
}
LIBMTP_mtpdevice_t *LIBMTP_Open_Raw_Device_Uncached(LIBMTP_raw_device_t *r) { (void)r; device.storage = &storage; return &device; }
void LIBMTP_Release_Device(LIBMTP_mtpdevice_t *d) { (void)d; }
int LIBMTP_Get_Storage(LIBMTP_mtpdevice_t *d, int const s) { (void)d; (void)s; return 0; }
void LIBMTP_Clear_Errorstack(LIBMTP_mtpdevice_t *d) { (void)d; }
/* scrub before freeing, as macOS does: anything still read from the entry afterwards is lost */
void LIBMTP_destroy_file_t(LIBMTP_file_t *f) { free(f->filename); memset(f, 0, sizeof *f); free(f); }
LIBMTP_file_t *LIBMTP_Get_Files_And_Folders(LIBMTP_mtpdevice_t *d, uint32_t const st, uint32_t const parent) {
    (void)d;
    DIR *dir = st == storage.id ? opendir(path_of(parent)) : NULL;
    if (!dir) return NULL;
    LIBMTP_file_t *head = NULL;
    for (struct dirent *e; (e = readdir(dir));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[2048];
        snprintf(p, sizeof p, "%s/%s", path_of(parent), e->d_name);
        struct stat s;
        stat(p, &s);
        LIBMTP_file_t *f = calloc(1, sizeof *f);
        f->item_id = id_of(p); f->filename = strdup(e->d_name); f->filesize = s.st_size;
        f->filetype = S_ISDIR(s.st_mode) ? LIBMTP_FILETYPE_FOLDER : LIBMTP_FILETYPE_UNKNOWN;
        f->next = head; head = f;
    }
    closedir(dir);
    return head;
}
int LIBMTP_Get_File_To_File(LIBMTP_mtpdevice_t *d, uint32_t id, char const *const to,
                            LIBMTP_progressfunc_t const f, void const *const x) {
    (void)d; (void)f; (void)x;
    return copy(paths[id], to);
}
int LIBMTP_Send_File_From_File(LIBMTP_mtpdevice_t *d, char const *const from, LIBMTP_file_t *const m,
                               LIBMTP_progressfunc_t const f, void const *const x) {
    (void)d; (void)f; (void)x;
    char p[2048];
    struct stat s;
    snprintf(p, sizeof p, "%s/%s", path_of(m->parent_id), m->filename);
    if (stat(from, &s) || (uint64_t)s.st_size != m->filesize || m->storage_id != storage.id
        || m->filetype != LIBMTP_FILETYPE_UNKNOWN || copy(from, p)) return -1;
    m->item_id = id_of(p);                                /* the device assigns it; libmtp reports it back */
    return 0;
}
int LIBMTP_Delete_Object(LIBMTP_mtpdevice_t *d, uint32_t id) { (void)d; return remove(paths[id]); }
uint32_t LIBMTP_Create_Folder(LIBMTP_mtpdevice_t *d, char *name, uint32_t parent, uint32_t st) {
    (void)d;
    char p[2048];
    snprintf(p, sizeof p, "%s/%s", path_of(parent), name);
    return st == storage.id && !mkdir(p, 0755) ? id_of(p) : 0;
}
