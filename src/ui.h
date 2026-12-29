#pragma once
#include "gfx.h"
/* How the screen should be refreshed after an event. */
typedef enum { R_NONE, R_FAST, R_PAGE, R_FULL } Refresh;
typedef enum { E_TAP, E_SWIPE, E_HOLD, E_DRAG, E_DRAG_END, E_SLEEP, E_WAKE } EventType;
typedef struct { EventType type; int x, y, x0, y0; } Event;  /* x0,y0: where the finger went down */
typedef struct {                                             /* the device */
    int (*wifi)(void); void (*set_wifi)(int);
    int (*airplane)(void); void (*set_airplane)(int);
    int (*light)(void); void (*set_light)(int);              /* 0..24 */
    int (*battery)(void); int (*charging)(void);             /* percent, or -1 if unknown */
} Device;
typedef struct { const char *asset_dir, *data_dir, *books_dir; Device dev; int w, h; } Config;
typedef struct Ui Ui;
Ui *ui_new(const Config *cfg);
Refresh ui_event(Ui *u, Event e);
void ui_draw(Ui *u, Canvas *c);
bool ui_update_wanted(Ui *u);                                /* true once: run the updater now */
void ui_update_line(Ui *u, const char *line);                /* what it says */
void ui_update_done(Ui *u, bool installed);
bool ui_restart(const Ui *u);                                /* quitting to start the new version */
bool ui_quit(const Ui *u);
bool ui_dark(const Ui *u);
void ui_free(Ui *u);                                         /* saves state */
