/* The browser simulator's side: the page sends touches and copies the canvas. */
#include "ui.h"
#include <emscripten.h>

static int wifi = 1, airplane, light = 12;
static int get_wifi(void) { return wifi && !airplane; }
static void set_wifi(int v) { wifi = v; if (v) airplane = 0; }
static int get_air(void) { return airplane; }
static void set_air(int v) { airplane = v; }
static int get_light(void) { return light; }
static int get_battery(void) { return 62; }
static int get_charging(void) { return 0; }
static void set_light(int v) { light = v; }

static Ui *u;
static Canvas c = {1072, 1448, NULL};

EMSCRIPTEN_KEEPALIVE int sim_start(void) {          /* also called after books are added */
    ui_free(u);
    if (!c.px) c.px = xrealloc(NULL, (size_t)c.w * c.h);
    Config cfg = {"/assets", "/data", "/books", {get_wifi, set_wifi, get_air, set_air, get_light, set_light, get_battery, get_charging}, c.w, c.h};
    u = ui_new(&cfg);
    if (u) ui_draw(u, &c);
    return u != NULL;
}
EMSCRIPTEN_KEEPALIVE int sim_event(int type, int x, int y, int x0, int y0) {
    Refresh r = ui_event(u, (Event){(EventType)type, x, y, x0, y0});
    while (ui_counting(u)) ui_count_step(u);
    if (r != R_NONE) ui_draw(u, &c);
    return r;
}
EMSCRIPTEN_KEEPALIVE uint8_t *sim_pixels(void) { return c.px; }
EMSCRIPTEN_KEEPALIVE int sim_dark(void) { return ui_dark(u); }
EMSCRIPTEN_KEEPALIVE int sim_light(void) { return light; }
EMSCRIPTEN_KEEPALIVE int sim_quit(void) { return ui_quit(u); }
int main(void) { return 0; }
