/* The Kindle side: screen (FBInk), touch (evdev), light and radios (lipc), sleep (powerd). */
#define _GNU_SOURCE
#include "ui.h"
#include <fbink.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stop;
static void on_signal(int s) { (void)s; stop = 1; }

static long prop_get(const char *publisher, const char *prop, long fallback) {
    char cmd[200], out[64];
    snprintf(cmd, sizeof cmd, "lipc-get-prop %s %s 2>/dev/null", publisher, prop);
    FILE *f = popen(cmd, "r");
    if (!f) return fallback;
    long v = fgets(out, sizeof out, f) ? atol(out) : fallback;
    pclose(f);
    return v;
}
static void prop_set(const char *publisher, const char *prop, long v) {
    char cmd[200];
    snprintf(cmd, sizeof cmd, "lipc-set-prop -i %s %s %ld >/dev/null 2>&1", publisher, prop, v);
    if (system(cmd)) fprintf(stderr, "failed: %s\n", cmd);
}
/* Airplane mode is the Kindle's "wireless off"; Wi-Fi is its Wi-Fi daemon. */
static int get_air(void) { return !prop_get("com.lab126.cmd", "wirelessEnable", 1); }
static void set_air(int on) { prop_set("com.lab126.cmd", "wirelessEnable", !on); }
static int get_wifi(void) { return !get_air() && prop_get("com.lab126.wifid", "enable", 0); }
static void set_wifi(int on) {
    if (on) prop_set("com.lab126.cmd", "wirelessEnable", 1);
    prop_set("com.lab126.wifid", "enable", on);
}
static int light_now = -1;
static int get_light(void) {
    if (light_now < 0) light_now = (int)prop_get("com.lab126.powerd", "flIntensity", 12);
    return light_now;
}
static void set_light(int v) {
    if (v == light_now) return;
    light_now = v;
    prop_set("com.lab126.powerd", "flIntensity", v);
}

/* asked at most once a minute: pages must not wait on it */
static int battery_pct = -1, battery_plugged;
static void battery_read(void) {
    static time_t at;
    time_t now = time(NULL);
    if (at && now - at < 60) return;
    at = now;
    battery_pct = (int)prop_get("com.lab126.powerd", "battLevel", -1);
    battery_plugged = prop_get("com.lab126.powerd", "isCharging", 0) != 0;
}
static int get_battery(void) { battery_read(); return battery_pct; }
static int get_charging(void) { battery_read(); return battery_plugged; }

/* ---- touch ---- */
typedef struct { int fd, max_x, max_y; } Touch;
static bool has_bit(const unsigned long *bits, int b) { return bits[b / (8 * sizeof *bits)] >> (b % (8 * sizeof *bits)) & 1; }
static Touch open_touch(void) {
    Touch t = {-1, 0, 0};
    for (int i = 0; i < 16; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long abs[2] = {0};
        struct input_absinfo x, y;
        if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs) >= 0 && has_bit(abs, ABS_MT_POSITION_X)
            && !ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &x) && !ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &y)) {
            ioctl(fd, EVIOCGRAB, 1);       /* the stock software must not see our touches */
            t.fd = fd; t.max_x = x.maximum; t.max_y = y.maximum;
            return t;
        }
        close(fd);
    }
    return t;
}
static long ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000;
}

/* ---- screen ---- */
static int fbfd;
static FBInkConfig fbcfg;
static bool present(Ui *u, Canvas *c, Refresh r) {
    ui_draw(u, c);
    if (ui_dark(u)) for (int i = 0; i < c->w * c->h; i++) c->px[i] = 255 - c->px[i];
    fbcfg.no_refresh = false;
    /* Ordinary changes never blink: only the part that differs is sent, as a partial update. The
       black-and-white mode did not show typed letters on this Kindle, so typing uses the same.
       A full flash clears ghosting on opening, waking and each new chapter. */
    static uint8_t *shown;
    size_t size = (size_t)c->w * c->h;
    Rect area = {0, 0, c->w, c->h};
    if (shown && r != R_FULL && !gfx_changed(shown, c->px, c->w, c->h, &area)) return true;
    if (!shown) shown = xrealloc(NULL, size);
    memcpy(shown, c->px, size);
    fbcfg.is_flashing = r == R_FULL;
    fbcfg.wfm_mode = r == R_FULL ? WFM_GC16 : WFM_GL16;
    /* pack the rows of that area together at the start of the canvas, which is redrawn next time anyway */
    for (int y = 0; y < area.h; y++)
        memmove(c->px + (size_t)y * area.w, c->px + (size_t)(area.y + y) * c->w + area.x, area.w);
    int rc = fbink_print_raw_data(fbfd, c->px, area.w, area.h, (size_t)area.w * area.h, area.x, area.y, &fbcfg);
    if (rc < 0) fprintf(stderr, "screen update failed: %d\n", rc);
    return rc >= 0;
}

/* The updater is a script beside the reader; each thing it says is shown as it says it. */
static void update(Ui *u, Canvas *c, const Config *cfg) {
    char cmd[1400], line[200];
    present(u, c, R_PAGE);
    if (get_air()) {
        ui_update_line(u, "Airplane mode is on.");
        ui_update_done(u, false);
        present(u, c, R_PAGE);
        return;
    }
    if (!get_wifi()) { set_wifi(1); sleep(8); }                     /* time to join a known network */
    prop_set("com.lab126.powerd", "preventScreenSaver", 1);
    snprintf(cmd, sizeof cmd, "sh '%s/../update.sh' /mnt/us 2>/dev/null", cfg->asset_dir);
    FILE *f = popen(cmd, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        ui_update_line(u, line);
        present(u, c, R_PAGE);
    }
    int status = f ? pclose(f) : -1;
    if (!f) ui_update_line(u, "It could not start.");
    prop_set("com.lab126.powerd", "preventScreenSaver", 0);
    ui_update_done(u, status == 0);
    present(u, c, R_PAGE);
}
int main(int argc, char **argv) {
    if (argc != 4) { fprintf(stderr, "usage: %s ASSETS DATA BOOKS\n", argv[0]); return 2; }
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, SIG_IGN);

    fbfd = fbink_open();
    fbcfg.is_quiet = true;
    fbcfg.ignore_alpha = true;
    if (fbfd < 0 || fbink_init(fbfd, &fbcfg) < 0) { fprintf(stderr, "cannot open the screen\n"); return 1; }
    FBInkState st = {0};
    fbink_get_state(&fbcfg, &st);
    fprintf(stderr, "device %s (%s), %ux%u\n", st.device_name, st.device_platform, st.view_width, st.view_height);

    Config cfg = {argv[1], argv[2], argv[3], {get_wifi, set_wifi, get_air, set_air, get_light, set_light, get_battery, get_charging},
                  (int)st.view_width, (int)st.view_height};
    Canvas c = {cfg.w, cfg.h, xrealloc(NULL, (size_t)cfg.w * cfg.h)};
    Ui *u = ui_new(&cfg);
    if (!u) return 1;
    /* leave at once if nothing can be drawn, rather than sit on a blank screen */
    if (!present(u, &c, R_FULL)) return 1;
    char trial[1100];                        /* a page is up: this version is good */
    snprintf(trial, sizeof trial, "%s/../trial", argv[1]);
    unlink(trial);

    Touch touch = open_touch();
    if (touch.fd < 0) { fprintf(stderr, "no touch screen found\n"); return 1; }
    fprintf(stderr, "touch range %d x %d\n", touch.max_x, touch.max_y);
    FILE *power = popen("lipc-wait-event -m com.lab126.powerd goingToScreenSaver,outOfScreenSaver 2>/dev/null", "r");

    struct pollfd p[2] = {{touch.fd, POLLIN, 0}, {power ? fileno(power) : -1, POLLIN, 0}};
    int x = 0, y = 0, x0 = 0, y0 = 0, down = 0, started = 0, moved = 0;
    long t0 = 0, t_moved = 0, last_drag = 0;
    bool asleep = false;
    char pbuf[256];
    while (!stop && !ui_quit(u)) {
        if (poll(p, 2, -1) < 0 && errno != EINTR) break;
        Refresh r = R_NONE;
        if (p[1].revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(p[1].fd, pbuf, sizeof pbuf - 1);
            if (n <= 0) p[1].fd = -1;
            else {
                pbuf[n] = 0;
                if (strstr(pbuf, "goingToScreenSaver")) {
                    asleep = true;
                    r = ui_event(u, (Event){E_SLEEP, 0, 0, 0, 0});
                    sleep(1);               /* let the stock screensaver draw first, then ours on top */
                } else if (strstr(pbuf, "outOfScreenSaver")) {
                    asleep = false;
                    sleep(1);
                    r = ui_event(u, (Event){E_WAKE, 0, 0, 0, 0});
                }
            }
        }
        struct input_event ev;
        while (read(touch.fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_X) x = (int)((long)ev.value * (cfg.w - 1) / touch.max_x);
            else if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_Y) y = (int)((long)ev.value * (cfg.h - 1) / touch.max_y);
            else if (ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID) {
                if (ev.value >= 0) { down = 1; started = 0; moved = 0; t0 = ms_now(); }
                else down = 0;
            } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH && !ev.value) down = 0;
            else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                if (down && !started) { x0 = x; y0 = y; started = 1; }
                if (started && !moved && (abs(x - x0) > cfg.w / 20 || abs(y - y0) > cfg.w / 20)) {
                    moved = 1; t_moved = ms_now();
                }
                if (asleep) { if (!down) started = 0; continue; }
                if (down && moved && ms_now() - last_drag > 60) {
                    last_drag = ms_now();
                    ui_event(u, (Event){E_DRAG, x, y, x0, y0});
                }
                if (!down && started) {                    /* finger lifted */
                    /* a press that rested before moving is a hold, and may highlight */
                    bool held = (moved ? t_moved : ms_now()) - t0 > 450;
                    Event e = {held ? E_HOLD : moved ? E_SWIPE : E_TAP, x, y, x0, y0};
                    Refresh got = ui_event(u, e);
                    if (moved && !held) {
                        Refresh g = ui_event(u, (Event){E_DRAG_END, x, y, x0, y0});
                        if (g > got) got = g;
                    }
                    if (got > r) r = got;
                    started = 0;
                }
            }
        }
        if (ui_update_wanted(u)) update(u, &c, &cfg);
        else if (r != R_NONE) present(u, &c, r);
    }
    ioctl(touch.fd, EVIOCGRAB, 0);
    if (power) { if (system("killall lipc-wait-event >/dev/null 2>&1")) {} pclose(power); }
    int code = ui_restart(u) ? 75 : 0;
    ui_free(u);
    fbink_close(fbfd);
    return code;
}
