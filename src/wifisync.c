/* The Sync screen's other half: lets the computer read and write the Kindle over Wi-Fi as it
   does over the cable, for as long as the screen is open.
   Usage: wifi-sync ROOT PORT [IDLE_SECONDS].  Each line printed is news for the screen.
   Every request must carry the code kept in ROOT/elegant-reader/sync-code.txt. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define HELLO "elegant-reader"

static const char *root;
static char code[8];
static int wrong;                             /* tries with the wrong code */
static time_t touched;                        /* when the files last changed; 0 once said to be settled */

static void say(const char *line) { puts(line); fflush(stdout); }

static void head(int fd, const char *status, long long length) {
    char h[200];
    int n = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Length: %lld\r\nConnection: close\r\n\r\n", status, length);
    if (write(fd, h, n) != n) return;
}
static void reply(int fd, const char *status, const char *body) {
    head(fd, status, (long long)strlen(body));
    if (write(fd, body, strlen(body)) < 0) return;
}

/* The path asked for, decoded. False unless it stays in the books, the reader or its data.
   *depth: how many names it has. */
static bool wanted(const char *in, char *out, size_t max, int *depth) {
    size_t n = 0;
    for (; *in && n + 1 < max; in++) {
        unsigned char c = *in;
        if (c == '%' && isxdigit((unsigned char)in[1]) && isxdigit((unsigned char)in[2])) {
            char hex[3] = {in[1], in[2], 0};
            c = (unsigned char)strtol(hex, NULL, 16);
            in += 2;
        }
        if (c < 32 || c == '\\') return false;
        out[n++] = (char)c;
    }
    out[n] = 0;
    if (*in) return false;
    *depth = 0;
    if (!*out) return true;
    for (const char *p = out;;) {
        size_t len = strcspn(p, "/");
        if (!len || (len == 1 && p[0] == '.') || (len == 2 && p[0] == '.' && p[1] == '.')) return false;
        ++*depth;
        if (!p[len]) break;
        p += len + 1;
    }
    if (!strcmp(out, "extensions")) return true;
    static const char *const mine[] = {"documents", "elegant-reader", "extensions/elegant-reader"};
    for (int i = 0; i < 3; i++) {
        size_t l = strlen(mine[i]);
        if (!strncmp(out, mine[i], l) && (!out[l] || out[l] == '/')) return true;
    }
    return false;
}
/* the folders themselves are never written over or removed */
static bool inside(const char *path, int depth) { return depth >= (strncmp(path, "extensions", 10) ? 2 : 3); }

static void list(int fd, const char *path, const char *full) {
    static char body[1 << 20];
    size_t n = 0;
    DIR *d = opendir(full);
    if (!d) { reply(fd, "404 Not Found", ""); return; }
    struct dirent *e;
    while ((e = readdir(d)) && n + 600 < sizeof body) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || strchr(e->d_name, '\n')) continue;
        if (!*path && strcmp(e->d_name, "documents") && strcmp(e->d_name, "elegant-reader") && strcmp(e->d_name, "extensions")) continue;
        if (!strcmp(path, "extensions") && strcmp(e->d_name, "elegant-reader")) continue;
        char at[2400];
        struct stat st;
        snprintf(at, sizeof at, "%s/%s", full, e->d_name);
        if (stat(at, &st)) continue;
        int dir = S_ISDIR(st.st_mode);
        n += snprintf(body + n, sizeof body - n, "%c\t%lld\t%s\n", dir ? 'd' : 'f', dir ? 0LL : (long long)st.st_size, e->d_name);
    }
    closedir(d);
    body[n] = 0;
    reply(fd, "200 OK", body);
}
static void send_file(int fd, const char *full) {
    struct stat st;
    FILE *f = fopen(full, "rb");
    if (!f || fstat(fileno(f), &st) || !S_ISREG(st.st_mode)) { if (f) fclose(f); reply(fd, "404 Not Found", ""); return; }
    head(fd, "200 OK", (long long)st.st_size);
    char buf[65536];
    for (size_t got; (got = fread(buf, 1, sizeof buf, f));)
        if (write(fd, buf, got) != (ssize_t)got) break;
    fclose(f);
}
/* Arrives beside its place and moves in only when whole. */
static bool put(int fd, const char *full, long long length, const char *got, size_t have) {
    char part[2400], was[2400];
    snprintf(part, sizeof part, "%s.part-er", full);
    snprintf(was, sizeof was, "%s.was", full);
    struct statvfs v;
    if (length < 0 || (!statvfs(root, &v) && (unsigned long long)length + (10 << 20) > (unsigned long long)v.f_bavail * v.f_frsize)) {
        reply(fd, "507 No Room", ""); return false;
    }
    FILE *f = fopen(part, "wb");
    if (!f) { reply(fd, "500 Error", ""); return false; }
    char buf[65536];
    long long done = 0;
    if (have > (unsigned long long)length) have = (size_t)length;
    if (have) done = (long long)fwrite(got, 1, have, f);
    while (done < length) {
        ssize_t r = read(fd, buf, sizeof buf);
        if (r <= 0) break;
        if (r > length - done) r = (ssize_t)(length - done);
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) break;
        done += r;
    }
    bool ok = !fflush(f) && !fsync(fileno(f));
    ok = !fclose(f) && ok && done == length;
    if (ok) {
        chmod(part, 0755);
        if (rename(part, full)) {                 /* a file in use may refuse: move it aside first */
            ok = !rename(full, was) && !rename(part, full);
            if (ok) unlink(was); else rename(was, full);
        }
    }
    if (!ok) unlink(part);
    reply(fd, ok ? "200 OK" : "500 Error", "");
    return ok;
}
static void wipe(const char *full) {
    DIR *d = opendir(full);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char at[2400];
            snprintf(at, sizeof at, "%s/%s", full, e->d_name);
            wipe(at);
        }
        closedir(d);
    }
    remove(full);
}

static void serve(int fd) {
    static char req[8192 + 1];
    size_t n = 0;
    char *end = NULL;
    while (!end && n < sizeof req - 1) {
        ssize_t r = read(fd, req + n, sizeof req - 1 - n);
        if (r <= 0) return;
        n += (size_t)r;
        req[n] = 0;
        end = strstr(req, "\r\n\r\n");
    }
    if (!end) return;
    end[2] = 0;                                    /* search the headers only */
    char method[8], target[4096];
    if (sscanf(req, "%7s %4095s", method, target) != 2) return;
    const char *given = strcasestr(req, "\r\nX-Code:");
    given = given ? given + 9 : "";
    while (*given == ' ') given++;
    if (strncmp(given, code, 6) || isdigit((unsigned char)given[6])) { wrong++; reply(fd, "403 Forbidden", ""); return; }
    static bool met;
    if (!met) { met = true; say("connected"); }

    if (!strcmp(method, "GET") && !strcmp(target, "/free")) {
        struct statvfs v;
        char body[32];
        snprintf(body, sizeof body, "%llu", statvfs(root, &v) ? 0ULL : (unsigned long long)v.f_bavail * v.f_frsize);
        reply(fd, "200 OK", body);
        return;
    }
    char *q = strstr(target, "?p="), path[1024], full[2100];
    int depth;
    if (!q || !wanted(q + 3, path, sizeof path, &depth)) { reply(fd, "400 Bad Request", ""); return; }
    *q = 0;
    snprintf(full, sizeof full, "%s%s%s", root, *path ? "/" : "", path);
    bool done = false;
    if (!strcmp(method, "GET") && !strcmp(target, "/list")) list(fd, path, full);
    else if (!strcmp(method, "GET") && !strcmp(target, "/get")) send_file(fd, full);
    else if (!strcmp(method, "PUT") && !strcmp(target, "/put") && inside(path, depth)) {
        const char *len = strcasestr(req, "\r\nContent-Length:");
        done = put(fd, full, len ? atoll(len + 17) : -1, end + 4, n - (size_t)(end + 4 - req));
    } else if (!strcmp(method, "POST") && !strcmp(target, "/delete") && inside(path, depth)) {
        wipe(full);
        done = access(full, F_OK) != 0;
        reply(fd, done ? "200 OK" : "500 Error", "");
    } else if (!strcmp(method, "POST") && !strcmp(target, "/mkdir") && *path) {
        done = !mkdir(full, 0755);
        reply(fd, done ? "200 OK" : "500 Error", "");
    } else reply(fd, "400 Bad Request", "");
    if (done) { if (!touched) say("changed"); touched = time(NULL); }
}

/* Six digits, kept, so that the computer need only be told once. */
static bool load_code(void) {
    char at[1100];
    snprintf(at, sizeof at, "%s/elegant-reader", root);
    mkdir(at, 0755);
    snprintf(at, sizeof at, "%s/elegant-reader/sync-code.txt", root);
    FILE *f = fopen(at, "r");
    if (f) { if (fscanf(f, "%6[0-9]", code) != 1) code[0] = 0; fclose(f); }
    if (strlen(code) == 6) return true;
    unsigned r = 0;
    FILE *u = fopen("/dev/urandom", "rb");
    if (!u || fread(&r, sizeof r, 1, u) != 1) { if (u) fclose(u); return false; }
    fclose(u);
    snprintf(code, sizeof code, "%06u", r % 1000000);
    if (!(f = fopen(at, "w"))) return false;
    fputs(code, f);
    return !fclose(f);
}
/* the address other things on the Wi-Fi would use */
static void address(void) {
    struct ifaddrs *all, *a;
    static char told[INET_ADDRSTRLEN];                /* said again only when it changes */
    char ip[INET_ADDRSTRLEN] = "", line[64];
    if (getifaddrs(&all)) return;
    for (a = all; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || (a->ifa_flags & IFF_LOOPBACK) || !(a->ifa_flags & IFF_UP)) continue;
        if (*ip && strncmp(a->ifa_name, "wlan", 4)) continue;
        inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, ip, sizeof ip);
    }
    freeifaddrs(all);
    if (strcmp(ip, told)) { snprintf(told, sizeof told, "%s", ip); snprintf(line, sizeof line, "address %s", ip); say(line); }
}

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    root = argv[1];
    int port = atoi(argv[2]), idle = argc > 3 ? atoi(argv[3]) : 600, one = 1;
    signal(SIGPIPE, SIG_IGN);
    int s = socket(AF_INET, SOCK_STREAM, 0), u = socket(AF_INET, SOCK_DGRAM, 0);
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(u, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in in = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (s < 0 || u < 0 || bind(s, (struct sockaddr *)&in, sizeof in) || bind(u, (struct sockaddr *)&in, sizeof in) || listen(s, 8) || !load_code()) {
        say("closed");
        return 1;
    }
    char line[32];
    snprintf(line, sizeof line, "code %s", code);
    say(line);
    address();
    struct pollfd p[2] = {{s, POLLIN, 0}, {u, POLLIN, 0}};
    time_t last = time(NULL);
    while (wrong < 10 && time(NULL) - last < idle) {
        if (touched && time(NULL) - touched >= 5) { touched = 0; say("settled"); }
        address();                                       /* Wi-Fi may come up after we do */
        if (poll(p, 2, 1000) <= 0) continue;
        if (p[1].revents & POLLIN) {                     /* "who is there?" */
            char ask[64];
            struct sockaddr_in from;
            socklen_t len = sizeof from;
            ssize_t got = recvfrom(u, ask, sizeof ask, 0, (struct sockaddr *)&from, &len);
            if (got > 0 && !strncmp(ask, HELLO "?", (size_t)got))
                sendto(u, HELLO, strlen(HELLO), 0, (struct sockaddr *)&from, len);
        }
        if (p[0].revents & POLLIN) {
            int fd = accept(s, NULL, NULL);
            if (fd < 0) continue;
            struct timeval t = {20, 0};
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
            int before = wrong;
            serve(fd);
            close(fd);
            if (wrong == before) last = time(NULL);
        }
    }
    say("closed");
    return 0;
}
