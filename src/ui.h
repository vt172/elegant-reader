#pragma once
#include "gfx.h"
/* How the screen should be refreshed after an event. */
typedef enum { R_NONE, R_FAST, R_PAGE, R_FULL } Refresh;
typedef enum { E_TAP, E_SWIPE, E_HOLD, E_DRAG, E_DRAG_END, E_SLEEP, E_WAKE } EventType;
typedef struct { EventType type; int x, y, x0, y0; } Event;  /* x0,y0: where the finger went down */
typedef struct { char ssid[64]; bool secured, known, current; } Network;
typedef struct {                                             /* the device */
    int (*wifi)(void); void (*set_wifi)(int);
    int (*airplane)(void); void (*set_airplane)(int);
    int (*light)(void); void (*set_light)(int);              /* 0..24 */
    int (*battery)(void); int (*charging)(void);             /* percent, or -1 if unknown */
    int (*networks)(Network *out, int max);                  /* looks round; slow */
    int (*join)(const char *ssid, const char *password);     /* NULL password: already known. 1 if it connected; slow */
} Device;
typedef struct { const char *asset_dir, *data_dir, *books_dir; Device dev; int w, h;
                 long big_book;        /* 0: the usual measure of a long book */
                 bool (*stop)(void);   /* "Cancel" touched while a long book opens; may be NULL */
                 long (*memory)(void); /* bytes to spare; may be NULL or 0 for unknown */ } Config;
typedef struct Ui Ui;
Ui *ui_new(const Config *cfg);
Refresh ui_event(Ui *u, Event e);
void ui_draw(Ui *u, Canvas *c);
bool ui_syncing(const Ui *u);                                /* the sync server should run */
bool ui_sync_screen(const Ui *u);                            /* its screen is open: stay awake */
bool ui_sync_always(const Ui *u);                            /* switched on: it never times out */
Refresh ui_sync_line(Ui *u, const char *line);               /* news from it */
bool ui_update_wanted(Ui *u);                                /* true once: run the updater now */
void ui_update_line(Ui *u, const char *line);                /* what it says */
void ui_update_done(Ui *u, bool installed);
bool ui_update_cancelled(const Ui *u);                        /* "Cancel" was tapped */
bool ui_restart(const Ui *u);                                /* quitting to start the new version */
bool ui_busy(const Ui *u);                                   /* something slow to do, once the screen says so */
Refresh ui_work(Ui *u);
bool ui_counting(const Ui *u);                               /* chapters are still to be counted */
void ui_count_step(Ui *u);                                   /* counts one; draws nothing */
int wifi_parse(const char *text, Network *out, int max);     /* what the Kindle says of the networks around */
bool ui_quit(const Ui *u);
bool ui_dark(const Ui *u);
void ui_free(Ui *u);                                         /* saves state */
