#define _GNU_SOURCE            /* memmem */
/* The Device page and what it leads to: Wi-Fi, sync and updates. */
#include "ui_internal.h"

/* The Kindle answers in blocks headed "Hash Index: n", one "name = value" to a line.
   A name seen twice (two bands) is listed once. */
static int wifi_add(Network *out, int n, int max, const Network *w) {
    if (!w->ssid[0]) return n;
    int i = 0;
    while (i < n && strcmp(out[i].ssid, w->ssid)) i++;
    if (i < n) out[i].known |= w->known;
    else if (n < max) out[n++] = *w;
    return n;
}
int wifi_parse(const char *text, Network *out, int max) {
    int n = 0;
    Network w = {0};
    for (const char *p = text; *p; ) {
        size_t len = strcspn(p, "\n");
        const char *end = p + len, *s = p;
        p = *end ? end + 1 : end;
        while (s < end && isspace((unsigned char)*s)) s++;
        while (end > s && isspace((unsigned char)end[-1])) end--;
        if (end - s >= 11 && !strncmp(s, "Hash Index:", 11)) { n = wifi_add(out, n, max, &w); memset(&w, 0, sizeof w); continue; }
        const char *eq = memchr(s, '=', (size_t)(end - s));
        if (!eq) continue;
        const char *k = eq, *v = eq + 1;
        while (k > s && k[-1] == ' ') k--;
        while (v < end && *v == ' ') v++;
        if (end - v >= 2 && *v == '"' && end[-1] == '"') { v++; end--; }   /* a name may hold quotes of its own */
        int kl = (int)(k - s), vl = (int)(end - v);
#define IS(name) (kl == (int)strlen(name) && !strncmp(s, name, (size_t)kl))
        if (IS("essid")) snprintf(w.ssid, sizeof w.ssid, "%.*s", vl, v);
        else if (IS("known")) w.known = vl == 3 && !strncmp(v, "yes", 3);
        else if (IS("secured") && vl == 3 && !strncmp(v, "yes", 3)) w.secured = true;
        else if (IS("key_mgmt") && (memmem(v, (size_t)vl, "WPA", 3) || memmem(v, (size_t)vl, "WEP", 3))) w.secured = true;
#undef IS
    }
    return wifi_add(out, n, max, &w);
}
bool ui_busy(const Ui *u) { return u->work != 0; }
Refresh ui_work(Ui *u) {
    Device *d = &u->cfg.dev;
    int job = u->work;
    u->work = 0;
    if (!job) return R_NONE;
    if (job == 3) { u->loading = true; open_book(u, u->opening); u->loading = false; return R_FULL; }   /* if it will not open, the page returns */
    if (job == 2) {
        u->refused = !d->join || !d->join(u->nets[u->net].ssid, u->nets[u->net].known ? NULL : u->pass);
        memset(u->pass, 0, sizeof u->pass);
    }
    u->nnets = d->networks ? d->networks(u->nets, 12) : 0;
    return R_PAGE;
}
/* One switch for the radio: off here is the Kindle's airplane mode. */
void draw_wifi(Ui *u) {
    way(u, LEFT, "BACK", A_DEVICE, 1);
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Wi-Fi");
    bool air = u->cfg.dev.airplane();
    const char *word[2] = {"on", "off"};
    for (int i = 0; i < 2; i++) {
        float x = 370 + i * 54;
        float ww = T(u, x, 105, 52, F_REGULAR, 24, 32, CENTER, 0, word[i]);
        if ((i == 0) == !air) box(u, x + (52 - ww) / 2, 137, ww, 3, INK);
        btn(u, x, 93, 54, 58, A_RADIO, i == 0);
    }
    const char *says = air ? "Off. The world may wait." : u->work == 2 ? "Joining." : u->work ? "Looking for networks."
        : u->refused ? "It would not let us in. Try again." : !u->nnets ? "No network in reach." : NULL;
    if (says) T(u, 60, 154, 416, F_ITALIC, 22, 30, LEFT, 0, says);
    for (int i = 0; !air && !u->work && i < u->nnets && i < 7; i++) {
        float y = 204 + i * 56;
        Network *w = &u->nets[i];
        float wide = w->current ? 320 : 416;
        T(u, 60, y, wide, F_REGULAR, 26, 44, LEFT, 0, fit(u, F_REGULAR, 26, 0, w->ssid, wide));
        if (w->current) T(u, 376, y, 100, F_ITALIC, 22, 44, RIGHT, 0, "joined");
        else btn(u, 50, y - 6, 436, 56, A_NETWORK, i);
    }
    if (!air && !u->work) {
        deed(u, "Look again", A_LOOK, 0);
    }
}
static const char *const PASS_KEYS[3][3] = {
    {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
    {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
    {"1234567890", "-_.@#$%&*!?", "+=/:;,()'\""},
};
void draw_join(Ui *u) {
    way(u, LEFT, "BACK", A_WIFI, 0);
    T(u, 56, 96, 424, F_REGULAR, 34, 42, LEFT, 0, fit(u, F_REGULAR, 34, 0, u->nets[u->net].ssid, 424));
    T(u, 56, 150, 424, F_ITALIC, 22, 30, LEFT, 0, "Its password, please.");
    /* shown as typed: there is no other way to check it on this screen */
    const char *p = u->pass;
    while (*p && tw(u, F_REGULAR, 32, p, 0) > 414) p++;
    float w = *p ? T(u, 56, 216, 424, F_REGULAR, 32, 44, LEFT, 0, p) : 0;
    box(u, 56 + w + 4, 222, 2, 32, INK);
    box(u, 56, 270, 424, 1, INK);
    for (int r = 0; r < 3; r++) {
        const char *keys = PASS_KEYS[u->layer][r];
        int n = (int)strlen(keys);
        float kw = n > 10 ? 47 : 52, left = (536 - n * kw) / 2, y = 470 + r * 62;
        for (int i = 0; i < n; i++) {
            char k[2] = {keys[i], 0};
            T(u, left + i * kw, y, kw, F_REGULAR, 30, 62, CENTER, 0, k);
            btn(u, left + i * kw, y, kw, 62, A_TYPE, (unsigned char)k[0]);
        }
    }
    T(u, 56, 668, 90, F_ITALIC, 22, 40, LEFT, 0, u->layer == 1 ? "abc" : "ABC");
    btn(u, 30, 664, 110, 50, A_LAYER, u->layer == 1 ? 0 : 1);
    T(u, 150, 668, 90, F_ITALIC, 22, 40, CENTER, 0, u->layer == 2 ? "abc" : "123");
    btn(u, 150, 664, 90, 50, A_LAYER, u->layer == 2 ? 0 : 2);
    T(u, 250, 668, 90, F_REGULAR, 22, 40, CENTER, 0, "space");
    btn(u, 250, 664, 90, 50, A_TYPE, ' ');
    T(u, 344, 668, 70, F_REGULAR, 22, 40, CENTER, 0, "delete");
    btn(u, 344, 664, 80, 50, A_ERASE, 0);
    float jw = T(u, 420, 666, 60, F_REGULAR, 28, 40, RIGHT, 0, "Join");
    box(u, 480 - jw, 704, jw, 2, INK);
    btn(u, 426, 664, 90, 50, A_JOIN, 0);
}
bool ui_sync_screen(const Ui *u) { return u->screen == S_SYNC || (u->screen == S_SLEEP && u->back == S_SYNC); }
bool ui_syncing(const Ui *u) { return !u->air && (u->sync_on || ui_sync_screen(u)); }
bool ui_sync_always(const Ui *u) { return u->sync_on; }
void set_sync(Ui *u, bool on) {
    char path[1200];
    snprintf(path, sizeof path, "%s/sync-on", u->cfg.data_dir);
    if (on) { FILE *f = fopen(path, "w"); if (f) fclose(f); }
    else remove(path);
    u->sync_on = on; u->sync_met = u->sync_over = false;
}
Refresh ui_sync_line(Ui *u, const char *line) {
    if (!strncmp(line, "code ", 5)) snprintf(u->sync_code, sizeof u->sync_code, "%.6s", line + 5);
    else if (!strncmp(line, "address ", 8)) snprintf(u->sync_address, sizeof u->sync_address, "%.39s", line + 8);
    else if (!strcmp(line, "connected")) {
        u->sync_met = true;
    } else if (!strcmp(line, "changed")) { u->stale = true; u->settled = false; }
    else if (!strcmp(line, "settled") && u->stale) {
        u->settled = true;                          /* a book is never interrupted: it waits for the library */
        if (u->screen == S_SYNC || u->screen == S_HOME || u->screen == S_ALL) begin_again(u);
    } else if (!strcmp(line, "closed")) u->sync_over = true;
    return u->screen == S_SYNC ? R_PAGE : R_NONE;
}
void draw_sync(Ui *u) {
    way(u, LEFT, "BACK", A_SYNC_DONE, 0);
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Sync");
    bool off = u->air;
    const char *says = off ? "Wi-Fi is off." : u->sync_over ? "Closed. Come back to open it again."
        : u->arrived && !u->sync_met ? "What your computer brought is in."
        : u->sync_on ? "On. Your computer may come in at any time."
        : u->sync_met ? "Your computer is here." : "Waiting for your computer.";
    T(u, 60, 154, 416, F_ITALIC, 22, 30, LEFT, 0, says);
    if (!off && !u->sync_over && *u->sync_code) {
        T(u, 60, 260, 416, F_ITALIC, 20, 26, LEFT, 0, "The code, if it asks:");
        T(u, 60, 300, 416, F_REGULAR, 58, 72, LEFT, .14f, u->sync_code);
        char at[64];
        snprintf(at, sizeof at, *u->sync_address ? "at %s" : "No network yet. Join one under Wi-Fi.", u->sync_address);
        T(u, 60, 390, 416, F_ITALIC, 20, 26, LEFT, 0, at);
    }
    deed(u, "Done", A_SYNC_DONE, 0);
}
bool ui_update_wanted(Ui *u) {
    if (u->updating != 1) return false;
    u->updating = 2;
    return true;
}
void ui_update_line(Ui *u, const char *line) {
    if (!strcmp(line, "Installing.")) u->installing = true;
    if (u->nupdate == 6) { memmove(u->update_lines, u->update_lines[1], sizeof u->update_lines[0] * 5); u->nupdate--; }
    snprintf(u->update_lines[u->nupdate++], 128, "%s", line);
}
bool ui_update_cancelled(const Ui *u) { return u->cancel; }
void ui_update_done(Ui *u, bool installed) {
    if (u->cancel && !installed) ui_update_line(u, "Stopped. Nothing has changed.");
    u->updating = installed ? 4 : 3;
}
bool ui_restart(const Ui *u) { return u->restart; }
void draw_update(Ui *u) {
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Update");
    for (int i = 0; i < u->nupdate; i++)
        T(u, 60, 200 + i * 44, 416, F_ITALIC, 24, 34, LEFT, 0, fit(u, F_ITALIC, 24, 0, u->update_lines[i], 416));
    if (u->updating < 3) {                          /* until it installs, you may think better of it */
        if (!u->installing && !u->cancel) deed(u, "Cancel", A_CANCEL, 0);
        return;
    }
    bool new = u->updating == 4;
    deed(u, new ? "Restart" : "Done", new ? A_RESTART : A_DEVICE, 1);
}
/* A sentence on the Device page. The underlined word is the switch, and the whole line takes the finger. */
static void sentence(Ui *u, float y, const char *lead, const char *word, Action a, int arg) {
    float x = 60 + T(u, 60, y, 416, F_REGULAR, 40, 56, LEFT, 0, lead) + 10;
    float w = T(u, x, y, 200, F_ITALIC, 40, 56, LEFT, 0, word);
    box(u, x, y + 55, w, 2, INK);
    T(u, x + w + 2, y, 20, F_REGULAR, 40, 56, LEFT, 0, ".");
    btn(u, 40, y - 6, 456, 70, a, arg);
}
#define COLOPHON 418         /* one paragraph: the hint, the version, the battery */
void draw_device(Ui *u) {
    Device *d = &u->cfg.dev;
    way(u, LEFT, "BACK", A_BACK, 0);
    btn(u, 0, 0, 536, 120, A_BACK, 0);             /* or a tap anywhere along the top */
    /* the page says how things stand */
    sentence(u, 178, "The page is", u->dark ? "black" : "white", A_DARK, !u->dark);
    sentence(u, 250, "Wi-Fi is", d->airplane() ? "off" : "on", A_WIFI, 0);
    sentence(u, 322, "Sync is", u->sync_on && !d->airplane() ? "on" : "off", A_SYNC, 0);
    T(u, 60, COLOPHON, 416, F_ITALIC, 21, 30, LEFT, 0, "Hold Wi-Fi or Sync for more.");
    /* and ends, as a book does, with a colophon */
    char number[96];
    char *named = strchr(u->version, ' ');
    if (named) snprintf(number, sizeof number, "Version %.*s, \xE2\x80\x9C%s\xE2\x80\x9D.", (int)(named - u->version), u->version, named + 1);
    else snprintf(number, sizeof number, "Version %s.", u->version);
    const char *newer = "Look for a newer one";
    float y = COLOPHON + 30, x = 60 + T(u, 60, y, 416, F_ITALIC, 21, 30, LEFT, 0, number) + 6;
    if (x + tw(u, F_ITALIC, 21, newer, 0) > 470) { x = 60; y += 30; }
    float w = T(u, x, y, 300, F_ITALIC, 21, 30, LEFT, 0, newer);
    box(u, x, y + 27, w, 1, INK);
    T(u, x + w + 1, y, 12, F_ITALIC, 21, 30, LEFT, 0, ".");
    btn(u, 40, COLOPHON + 30, 456, y - COLOPHON + 8, A_UPDATE, 0);
    int battery = d->battery();
    if (battery >= 0) {
        char line[64];
        snprintf(line, sizeof line, d->charging() ? "Charging, at %d%%." : "%d%% of the battery remains.", battery > 100 ? 100 : battery);
        T(u, 60, y + 30, 416, F_ITALIC, 21, 30, LEFT, 0, line);
    }
    /* brightness at the foot, where a thumb already is; its two ends name it */
    float at = TRACK_X + TRACK_W * d->light() / 24.0f;
    box(u, TRACK_X, TRACK_Y, TRACK_W, 1, INK);
    box(u, TRACK_X, TRACK_Y - 1, at - TRACK_X, 3, INK);
    gfx_circle(u->c, (int)(at * u->s), (int)((TRACK_Y + .5f) * u->s), (int)(10 * u->s), INK);
    T(u, 60, FOOT, 60, F_ITALIC, 22, 40, LEFT, 0, "dim");
    T(u, 396, FOOT, 80, F_ITALIC, 22, 40, RIGHT, 0, "bright");
}
