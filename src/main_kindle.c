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
#include <sys/wait.h>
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
/* Airplane mode is the Kindle's "wireless off", shown to the reader as Wi-Fi off; Wi-Fi is its Wi-Fi daemon. */
static int get_air(void) { return !prop_get("com.lab126.cmd", "wirelessEnable", 1); }
static void set_air(int on) { prop_set("com.lab126.cmd", "wirelessEnable", !on); }
static int get_wifi(void) { return !get_air() && prop_get("com.lab126.wifid", "enable", 0); }
static void set_wifi(int on) {
    if (on) prop_set("com.lab126.cmd", "wirelessEnable", 1);
    prop_set("com.lab126.wifid", "enable", on);
}
/* Runs a lipc tool without a shell, so a network's name cannot be taken for a command. */
static void run(const char *const argv[], const char *in, char *out, size_t max) {
    int to[2], from[2];
    if (out) out[0] = 0;
    if (pipe(to)) return;
    if (pipe(from)) { close(to[0]); close(to[1]); return; }
    pid_t pid = fork();
    if (!pid) {
        dup2(to[0], 0); dup2(from[1], 1); dup2(from[1], 2);       /* its complaints go to the log too */
        close(to[0]); close(to[1]); close(from[0]); close(from[1]);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    close(to[0]); close(from[1]);
    if (in && write(to[1], in, strlen(in)) < 0) fprintf(stderr, "could not speak to %s\n", argv[0]);
    close(to[1]);
    char spare[512];
    size_t n = 0;
    for (;;) {
        bool room = out && n + 1 < max;
        ssize_t got = read(from[0], room ? out + n : spare, room ? max - 1 - n : sizeof spare);
        if (got <= 0) break;
        if (room) n += (size_t)got;
    }
    if (out) out[n] = 0;
    close(from[0]);
    if (pid > 0) waitpid(pid, NULL, 0);
}
static bool wifi_says(const char *prop, const char *want) {
    char out[64];
    run((const char *const[]){"lipc-get-prop", "com.lab126.wifid", prop, NULL}, NULL, out, sizeof out);
    return !strncmp(out, want, strlen(want));
}
static const char *net_log;                  /* what the Kindle last said, for when it says something new */
static int networks(Network *found, int max) {
    static char out[32768], now[4096];
    if (!get_wifi()) { set_wifi(1); sleep(3); }
    run((const char *const[]){"lipc-set-prop", "com.lab126.wifid", "scan", "", NULL}, NULL, NULL, 0);
    for (int i = 0; i < 40; i++) { usleep(250000); if (i > 3 && wifi_says("scanState", "idle")) break; }
    run((const char *const[]){"lipc-hash-prop", "-n", "com.lab126.wifid", "scanList", NULL}, NULL, out, sizeof out);
    int n = wifi_parse(out, found, max);
    if (wifi_says("cmState", "CONNECTED")) {
        Network here[1];
        run((const char *const[]){"lipc-hash-prop", "-n", "com.lab126.wifid", "currentEssid", NULL}, "{index = (0)}\n", now, sizeof now);  /* it must be asked which */
        if (wifi_parse(now, here, 1)) {
            int i = 0;
            while (i < n && strcmp(found[i].ssid, here[0].ssid)) i++;
            if (i == n) { found[i = 0] = here[0]; if (!n) n = 1; }
            Network w = found[i];
            memmove(found + 1, found, (size_t)i * sizeof *found);
            w.current = true;
            found[0] = w;                    /* the one we are on comes first */
        }
    }
    FILE *f = net_log ? fopen(net_log, "w") : NULL;       /* what was said, should the list look wrong */
    if (f) {
        char state[200];
        run((const char *const[]){"lipc-get-prop", "com.lab126.wifid", "cmState", NULL}, NULL, state, sizeof state);
        fprintf(f, "%d networks\ncmState: %s\nscanList:\n%s\ncurrentEssid:\n%s\n", n, state, out, now);
        fclose(f);
    }
    return n;
}
static void quoted(const char *in, char *out, size_t max) {
    size_t n = 0;
    for (; *in && n + 3 < max; in++) { if (*in == '"' || *in == '\\') out[n++] = '\\'; out[n++] = *in; }
    out[n] = 0;
}
/* The Kindle wants the key made from the password, not the password, which also stays off the command line. */
static void wifi_key(const char *ssid, const char *password, char *out, size_t max) {
    char in[80], all[600];
    snprintf(in, sizeof in, "%s\n", password);
    run((const char *const[]){"wpa_passphrase", ssid, NULL}, in, all, sizeof all);
    char *psk = strstr(all, "\tpsk=");
    if (psk && strcspn(psk + 5, "\r\n") == 64) snprintf(out, max, "%.64s", psk + 5);
    else snprintf(out, max, "%s", password);
}
/* password: NULL for a network the Kindle already knows, "" for an open one. */
static int join(const char *ssid, const char *password) {
    if (password) {
        char s[140], p[140], key[80] = "", profile[400];
        if (*password) wifi_key(ssid, password, key, sizeof key);
        quoted(ssid, s, sizeof s); quoted(key, p, sizeof p);
        if (*password) snprintf(profile, sizeof profile, "{essid=\"%s\", smethod=\"wpa2\", secured=\"yes\", psk=\"%s\"}\n", s, p);
        else snprintf(profile, sizeof profile, "{essid=\"%s\", smethod=\"open\", secured=\"no\"}\n", s);
        run((const char *const[]){"lipc-hash-prop", "com.lab126.wifid", "createProfile", NULL}, profile, NULL, 0);
    }
    run((const char *const[]){"lipc-set-prop", "com.lab126.wifid", "cmConnect", ssid, NULL}, NULL, NULL, 0);
    for (int i = 0; i < 40; i++) {
        usleep(500000);
        if (i > 3 && wifi_says("cmState", "CONNECTED")) return 1;
    }
    return 0;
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
/* When a touch happened. Since 1970, so too large for a long here. */
static long long ms_of(const struct input_event *e) { return e->input_event_sec * 1000LL + e->input_event_usec / 1000; }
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

static long spare_memory(void) {
    char line[128];
    long kb = 0, v;
    FILE *f = fopen("/proc/meminfo", "r");
    while (f && fgets(line, sizeof line, f)) {
        if (sscanf(line, "MemAvailable: %ld", &v) == 1) { kb = v; break; }
        if (sscanf(line, "MemFree: %ld", &v) == 1 || sscanf(line, "Cached: %ld", &v) == 1) kb += v;   /* older kernels */
    }
    if (f) fclose(f);
    return kb > (1L << 20) ? 1L << 30 : kb * 1024;
}

/* While a long book is being laid out nothing else reads the screen: was its foot, where "Cancel"
   stands, touched? */
static const Touch *finger;
static int screen_h;
static bool stop_asked(void) {
    static int y;
    struct input_event ev;
    bool asked = false;
    while (finger && read(finger->fd, &ev, sizeof ev) == sizeof ev)
        if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_Y) y = (int)((long)ev.value * (screen_h - 1) / finger->max_y);
        else if (ev.type == EV_SYN && ev.code == SYN_REPORT && y > screen_h * 5 / 6) asked = true, y = 0;
    return asked;
}

/* The updater is a script beside the reader; each thing it says is shown as it says it. */
static void update(Ui *u, Canvas *c, const Config *cfg, const Touch *touch) {
    char cmd[1400], buf[400];
    present(u, c, R_PAGE);
    if (get_air()) {
        ui_update_line(u, "Wi-Fi is off.");
        ui_update_done(u, false);
        present(u, c, R_PAGE);
        return;
    }
    int wait = 0;
    if (!get_wifi()) { set_wifi(1); wait = 8; }                     /* time to join a known network */
    prop_set("com.lab126.powerd", "preventScreenSaver", 1);
    snprintf(cmd, sizeof cmd, "sleep %d; exec sh '%s/../update.sh' /mnt/us 2>/dev/null", wait, cfg->asset_dir);
    int out[2] = {-1, -1};
    pid_t pid = pipe(out) ? -1 : fork();
    if (!pid) {
        setpgid(0, 0);                                              /* so that Cancel reaches the download */
        dup2(out[1], 1);
        close(out[0]); close(out[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    if (out[1] >= 0) close(out[1]);
    if (pid > 0) setpgid(pid, pid);
    struct pollfd p[2] = {{out[0], POLLIN, 0}, {touch->fd, POLLIN, 0}};
    int x = 0, y = 0, held = 0, n = 0;
    bool stopped = false;
    while (pid > 0) {
        if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        struct input_event ev;
        while (read(touch->fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_X) x = (int)((long)ev.value * (cfg->w - 1) / touch->max_x);
            else if (ev.type == EV_ABS && ev.code == ABS_MT_POSITION_Y) y = (int)((long)ev.value * (cfg->h - 1) / touch->max_y);
            else if (ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID && ev.value >= 0) held = 1;
            else if (ev.type == EV_SYN && ev.code == SYN_REPORT) continue;
            else if (held && ((ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID) ||
                              (ev.type == EV_KEY && ev.code == BTN_TOUCH && !ev.value))) {
                held = 0;
                if (ui_event(u, (Event){E_TAP, x, y, x, y}) != R_NONE) present(u, c, R_PAGE);
                if (ui_update_cancelled(u) && !stopped) { stopped = true; kill(-pid, SIGTERM); }
            }
        }
        if (!(p[0].revents & (POLLIN | POLLHUP))) continue;
        ssize_t got = read(out[0], buf + n, sizeof buf - 1 - n);
        if (got <= 0) break;
        n += got;
        buf[n] = 0;
        for (char *nl; (nl = strchr(buf, '\n'));) {
            *nl = 0;
            if (!stopped) ui_update_line(u, buf);
            else if (!strcmp(buf, "Installing.")) ui_update_line(u, buf);  /* too late: it finishes */
            n -= nl + 1 - buf;
            memmove(buf, nl + 1, n + 1);
            present(u, c, R_PAGE);
        }
        if (n == sizeof buf - 1) n = 0;
    }
    if (out[0] >= 0) close(out[0]);
    int status = -1;
    if (pid > 0) while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    else ui_update_line(u, "It could not start.");
    prop_set("com.lab126.powerd", "preventScreenSaver", 0);
    ui_update_done(u, pid > 0 && WIFEXITED(status) && !WEXITSTATUS(status));
    present(u, c, R_PAGE);
}
/* The server behind the Sync screen: a program beside the reader, run only while the screen is open. */
#define SYNC_PORT "8737"
static struct { pid_t pid; int fd; size_t n; char buf[256]; } server = {0, -1, 0, ""};
static bool awake;                            /* asleep, it could not be reached: only its screen insists */
static void stay_awake(bool on) {
    if (on != awake) prop_set("com.lab126.powerd", "preventScreenSaver", awake = on);
}
static void door(const char *what) {          /* the Kindle refuses incoming connections unless told */
    char cmd[200];
    for (int i = 0; i < 2; i++) {
        snprintf(cmd, sizeof cmd, "iptables %s INPUT -p %s --dport " SYNC_PORT " -j ACCEPT 2>/dev/null", what, i ? "udp" : "tcp");
        if (system(cmd)) {}
    }
}
static void sync_stop(void) {
    if (server.pid <= 0) return;
    kill(server.pid, SIGTERM);
    waitpid(server.pid, NULL, 0);
    if (server.fd >= 0) close(server.fd);
    server.pid = 0; server.fd = -1;
    door("-D");
}
static void sync_start(const Config *cfg, bool always) {
    int out[2];
    if (get_air() || pipe(out)) return;
    if (!get_wifi()) set_wifi(1);
    door("-I");
    server.n = 0;
    server.pid = fork();
    if (!server.pid) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        dup2(out[1], 1);
        close(out[0]); close(out[1]);
        char bin[1200];
        snprintf(bin, sizeof bin, "%s/../wifi-sync", cfg->asset_dir);
        execl(bin, bin, "/mnt/us", SYNC_PORT, always ? "2000000000" : "1800", (char *)NULL);
        printf("closed\n");
        fflush(stdout);
        _exit(127);
    }
    close(out[1]);
    if (server.pid < 0) { close(out[0]); server.pid = 0; door("-D"); return; }
    server.fd = out[0];
}
static Refresh sync_read(Ui *u) {
    Refresh r = R_NONE;
    size_t at = server.n < sizeof server.buf - 1 ? server.n : 0;
    ssize_t got = read(server.fd, server.buf + at, sizeof server.buf - 1 - at);
    if (got <= 0) { close(server.fd); server.fd = -1; return r; }
    server.n = at + (size_t)got;
    server.buf[server.n] = 0;
    for (char *nl; (nl = strchr(server.buf, '\n')); ) {
        *nl = 0;
        Refresh g = ui_sync_line(u, server.buf);
        if (g > r) r = g;
        server.n -= (size_t)(nl + 1 - server.buf);
        memmove(server.buf, nl + 1, server.n + 1);
    }
    return r;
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

    Config cfg = {argv[1], argv[2], argv[3], {get_wifi, set_wifi, get_air, set_air, get_light, set_light, get_battery, get_charging, networks, join},
                  (int)st.view_width, (int)st.view_height, 0, stop_asked, spare_memory};
    static char log_path[1100];              /* what the Kindle said of the networks, should the list look wrong */
    snprintf(log_path, sizeof log_path, "%s/wifi-log.txt", argv[2]);
    net_log = log_path;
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
    finger = &touch;
    screen_h = cfg.h;
    fprintf(stderr, "touch range %d x %d\n", touch.max_x, touch.max_y);
    FILE *power = popen("lipc-wait-event -m com.lab126.powerd goingToScreenSaver,outOfScreenSaver 2>/dev/null", "r");

    struct pollfd p[3] = {{touch.fd, POLLIN, 0}, {power ? fileno(power) : -1, POLLIN, 0}, {-1, POLLIN, 0}};
    int x = 0, y = 0, x0 = 0, y0 = 0, down = 0, started = 0, moved = 0;
    long long t0 = 0, t_moved = 0;
    long last_drag = 0;
    bool asleep = false;
    char pbuf[256];
    while (!stop && !ui_quit(u)) {
        if (ui_syncing(u) && !server.pid) sync_start(&cfg, ui_sync_always(u));
        if (!ui_syncing(u)) sync_stop();
        stay_awake(server.fd >= 0 && ui_sync_screen(u));
        p[2].fd = server.fd;
        p[2].revents = 0;
        int ready = poll(p, 3, ui_counting(u) && !asleep && !down ? 0 : -1);    /* idle time counts pages */
        if (ready < 0 && errno != EINTR) break;
        Refresh r = R_NONE;
        if (server.fd >= 0 && (p[2].revents & (POLLIN | POLLHUP))) r = sync_read(u);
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
                if (ev.value >= 0) { down = 1; started = 0; moved = 0; t0 = ms_of(&ev); }
                else down = 0;
            } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH && !ev.value) down = 0;
            else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                if (down && !started) { x0 = x; y0 = y; started = 1; }
                if (started && !moved && (abs(x - x0) > cfg.w / 20 || abs(y - y0) > cfg.w / 20)) {
                    moved = 1; t_moved = ms_of(&ev);
                }
                if (asleep) { if (!down) started = 0; continue; }
                if (down && moved && ms_now() - last_drag > 60) {
                    last_drag = ms_now();
                    ui_event(u, (Event){E_DRAG, x, y, x0, y0});
                }
                if (!down && started) {                    /* finger lifted */
                    /* a press that rested before moving is a hold, and may highlight */
                    bool held = (moved ? t_moved : ms_of(&ev)) - t0 > 450;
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
        if (ui_update_wanted(u)) update(u, &c, &cfg, &touch);
        else if (r != R_NONE) present(u, &c, r);
        if (ui_busy(u)) {                                     /* the screen has said so; now do it */
            present(u, &c, ui_work(u));
            struct input_event ev;                            /* taps made while waiting meant nothing */
            while (read(touch.fd, &ev, sizeof ev) == sizeof ev) {}
            down = started = 0;
        }
        if (!ready && !asleep && !down) ui_count_step(u);    /* never under a finger */
    }
    sync_stop();
    stay_awake(false);
    ioctl(touch.fd, EVIOCGRAB, 0);
    if (power) { if (system("killall lipc-wait-event >/dev/null 2>&1")) {} pclose(power); }
    int code = ui_restart(u) ? 75 : 0;
    ui_free(u);
    fbink_close(fbfd);
    return code;
}
