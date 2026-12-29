/* Simulator: runs the reader without a Kindle and saves screens as PGM pictures.
   sim ASSETS DATA BOOKS  then commands on stdin:
     tap X Y | hold X Y [X2 Y2] | swipe X0 Y0 X1 Y1 | sleep | wake | shot FILE
   Coordinates are mockup units (536 x 724). */
#include "ui.h"

static int wifi = 1, airplane, light = 12;
static char here[64];
static int networks(Network *out, int max) {
    int n = wifi_parse("Hash Index: 0\n\tbssid = \"00:00:00:00:00:00\"\n\tessid = \"Home\"\n\tsecured = \"yes\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"WPA2 PSK\"\n\nHash Index: 1\n\tbssid = \"00:00:00:00:00:01\"\n\tessid = \"The Neighbours\"\n\tsecured = \"yes\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"WPA2 PSK\"\n\nHash Index: 2\n\tbssid = \"00:00:00:00:00:02\"\n\tessid = \"Cafe\"\n\tsecured = \"no\"\n\tknown = \"no\"\n\tnetid = (-1)\n\tsignal = (3)\n\tkey_mgmt = \"NONE\"\n\n", out, max);
    for (int i = 0; i < n; i++) out[i].current = !strcmp(out[i].ssid, here);
    return n;
}
static int join(const char *ssid, const char *password) { snprintf(here, sizeof here, "%s", ssid); return 1; }
static int get_wifi(void) { return wifi; }
static void set_wifi(int v) { wifi = v; }
static int get_air(void) { return airplane; }
static void set_air(int v) { airplane = v; }
static int get_light(void) { return light; }
static int get_battery(void) { const char *e = getenv("ER_BATTERY"); return e ? atoi(e) : 62; }
static int get_charging(void) { return 0; }
static void set_light(int v) { light = v; }

static void shot(Ui *u, Canvas *c, const char *path) {
    ui_draw(u, c);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P5\n%d %d\n255\n", c->w, c->h);
    for (int i = 0; i < c->w * c->h; i++) fputc(ui_dark(u) ? 255 - c->px[i] : c->px[i], f);
    fclose(f);
}
int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: %s ASSETS DATA BOOKS\n", argv[0]); return 2; }
    Config cfg = {argv[1], argv[2], argv[3], {get_wifi, set_wifi, get_air, set_air, get_light, set_light, get_battery, get_charging, networks, join}, 1072, 1448, 0, 0, 0};
    Ui *u = ui_new(&cfg);
    if (!u) return 1;
    Canvas c = {cfg.w, cfg.h, xrealloc(NULL, (size_t)cfg.w * cfg.h)};
    ui_draw(u, &c);
    char line[512], cmd[16], file[400];
    while (!ui_quit(u) && fgets(line, sizeof line, stdin)) {
        float a = 0, b = 0, d = 0, e = 0;
        if (sscanf(line, "%15s", cmd) != 1) continue;
        Event ev = {0};
        if (!strcmp(cmd, "shot")) { if (sscanf(line, "%*s %399s", file) == 1) shot(u, &c, file); continue; }
        int n = sscanf(line, "%*s %f %f %f %f", &a, &b, &d, &e);
        ev.x0 = (int)(a * 2); ev.y0 = (int)(b * 2);
        ev.x = n >= 4 ? (int)(d * 2) : ev.x0; ev.y = n >= 4 ? (int)(e * 2) : ev.y0;
        if (!strcmp(cmd, "tap")) ev.type = E_TAP;
        else if (!strcmp(cmd, "hold")) ev.type = E_HOLD;
        else if (!strcmp(cmd, "swipe")) ev.type = E_SWIPE;
        else if (!strcmp(cmd, "sleep")) ev.type = E_SLEEP;
        else if (!strcmp(cmd, "wake")) ev.type = E_WAKE;
        else { fprintf(stderr, "unknown command %s\n", cmd); return 2; }
        bool was = ui_syncing(u);
        ui_event(u, ev);
        if (ui_syncing(u) && !was) {              /* the simulator only pretends */
            ui_sync_line(u, "code 482913");
            ui_sync_line(u, "address 192.168.1.20");
        }
        if (ui_busy(u)) ui_work(u);
        while (ui_counting(u)) ui_count_step(u);
        if (ui_update_wanted(u)) {                /* the simulator only pretends */
            ui_update_line(u, "Looking for a newer version.");
            ui_update_line(u, "Fetching the next one.");
            ui_update_line(u, "It is ready.");
            ui_update_done(u, true);
        }
        ui_draw(u, &c);             /* hit areas follow what is on screen */
    }
    ui_free(u);
    free(c.px);
    return 0;
}
