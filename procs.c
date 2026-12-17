// procs.c - see procs.h. A payload sent through the ELF loader's port is called "payload.elf" whatever it is, and so is
// every FruitBasket app. But an app writes its owner file as it starts, and what it writes is made of the time and its
// own pid (client.c: seconds * 1000003 ^ microseconds ^ pid << 16). With the file's time that leaves at most one pid in
// each 16 or so. An app that started alone is settled by that. The ones phoned starts together at boot are not (the PS5's
// disk keeps whole seconds only), so for those fs_learn() takes the order of phoned's log: each launch is the next pid.
// Anything less clear stays unnamed.
#include "procs.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define LOAD_US 10000000LL      // a process starts at most this long before it makes its token (its ELF is loaded between)
#define BURST_S 3               // ...and much sooner in fact: 2 s at most in the boot that was measured
#define CLOCK_US 12000LL        // two readings of the clock may disagree by this much
#define WRITE_US 50000LL        // and the file is written at most this long after (less than one pid's worth, 65.5 ms)
#define PROCS 512

int fs_apps_read(const char *root, struct fs_app *out, int max) {
    char p[256], line[160]; int n = 0;
    snprintf(p, sizeof p, "%s/phoned/apps", root);
    FILE *f = fopen(p, "r"); if (!f) return 0;
    while (n < max && fgets(line, sizeof line, f)) {    // "<slug>\t<name>\t<version>"
        char *a = strchr(line, '\t'); if (!a || a == line || a - line > 23) continue;
        *a++ = 0; a[strcspn(a, "\r\n")] = 0; char *v = strchr(a, '\t'); if (v) *v++ = 0;
        if (strchr(line, '/') || line[0] == '.') continue;
        struct fs_app *o = &out[n]; memset(o, 0, sizeof *o);
        snprintf(o->slug, sizeof o->slug, "%.23s", line); snprintf(o->name, sizeof o->name, "%.47s", *a ? a : line);
        snprintf(o->version, sizeof o->version, "%.15s", v ? v : "");
        struct stat st; snprintf(p, sizeof p, "%s/apps/%s/owner", root, o->slug);
        if (!stat(p, &st)) { o->owner = (int64_t)st.st_mtim.tv_sec; o->owner_ns = (int32_t)st.st_mtim.tv_nsec; }
        FILE *t = fopen(p, "r");
        if (t) { char e = 0; o->has_token = fscanf(t, "%8x%c", &o->token, &e) == 1; fclose(t); }
        n++;
    }
    fclose(f); return n;
}
int fs_host_pid(const char *root) {
    char p[256]; int pid = 0; snprintf(p, sizeof p, "%s/phoned/owner", root);
    FILE *f = fopen(p, "r"); if (!f) return 0;
    if (fscanf(f, "phoned %d-", &pid) != 1 || pid < 0) pid = 0;
    fclose(f); return pid;
}

struct proc { int pid, app; char comm[21]; int64_t start, start_us, rss; };
static int fits(const struct proc *p, const struct fs_app *a) {
    if (strcmp(p->comm, "payload.elf") || p->app != -1 || !a->owner || !a->has_token || !p->start) return 0;
    int64_t wrote = a->owner * 1000000 + a->owner_ns / 1000;
    for (int64_t s = a->owner - 1; s <= a->owner + 1; s++) {        // (the token may be of the second before)
        uint32_t us = a->token ^ (uint32_t)((uint64_t)s * 1000003u) ^ (uint32_t)p->pid << 16;
        if (us >= 1000000) continue;
        int64_t made = s * 1000000 + us, age = made - p->start_us, late = wrote - made;
        if (age < -CLOCK_US || age > LOAD_US) continue;
        if (a->owner_ns ? late >= -CLOCK_US && late <= WRITE_US : late > -1000000 && late <= WRITE_US) return 1;
    }
    return 0;
}
// the system's own: never in the list (names seen in this console's log, firmware 13.60)
static int is_system(const char *c) {
    return !strncmp(c, "Sce", 3) || !strncmp(c, "Agc", 3) || !strncmp(c, "orbis_", 6);
}
static void put(struct fs_list *l, int kind, const struct proc *p, const char *name, int self, int64_t now) {
    l->total++; if (l->n == FS_ROWS) return;
    struct fs_row *r = &l->row[l->n++]; memset(r, 0, sizeof *r);
    r->kind = kind; r->pid = p->pid; r->self = p->pid == self; snprintf(r->name, sizeof r->name, "%s", name);
    r->mem_mb = p->rss < 0 || p->rss > (16 << 20) / KP_PAGE_KB ? -1 : (int)((p->rss * KP_PAGE_KB + 512) / 1024);
    r->run_s = p->start && now >= p->start ? now - p->start : -1;
}

static int parse(const void *buf, size_t len, struct proc P[PROCS]) {
    const unsigned char *b = buf; int n = 0;
    for (size_t at = 0; at + KP_NEED <= len && n < PROCS;) {
        int32_t size; memcpy(&size, b + at, 4);
        if (size < KP_NEED || (size_t)size > len - at) break;   // (a cut or unknown record: stop, never guess)
        const unsigned char *k = b + at; at += (size_t)size;
        struct proc *p = &P[n]; int32_t pid; memcpy(&pid, k + KP_PID, 4); if (pid <= 0) continue;
        p->pid = pid; p->app = -1; memcpy(&p->rss, k + KP_RSS, 8); memcpy(&p->start, k + KP_START, 8);
        int64_t us; memcpy(&us, k + KP_START + 8, 8); if (p->start < 0 || p->start > 1LL << 40) p->start = 0;
        p->start_us = p->start * 1000000 + (us >= 0 && us < 1000000 ? us : 0);
        memcpy(p->comm, k + KP_COMM, 20); p->comm[20] = 0; n++;
    }
    return n;
}

int fs_game_pid(const void *buf, size_t len) {
    static struct proc P[PROCS]; int n = parse(buf, len, P), pid = 0;   // (one caller: the worker)
    if (!n) return -1;
    for (int i = 0; i < n; i++) if (!strcmp(P[i].comm, "eboot.bin")) { if (pid) return -1; pid = P[i].pid; }
    return pid;
}

// ---- phoned's log ----
static int launches_in(const char *path, struct fs_launch *out, int max, int n) {
    FILE *f = fopen(path, "r"); if (!f) return n;
    char line[256], slug[24], what[16]; int whole = 1;
    while (fgets(line, sizeof line, f)) {
        int start = whole, h, m, s, at = 0; whole = strchr(line, '\n') != NULL;
        if (!start || sscanf(line, "%2d:%2d:%2d %n", &h, &m, &s, &at) != 3 || !at) continue;
        const char *t = line + at;
        if (!strncmp(t, "---- ", 5) && strstr(t, " start (protocol ")) { n = 0; continue; }   // a new phoned: launches of its own
        if (!(sscanf(t, "app %23[^: ]: %15s", slug, what) == 2 && !strcmp(what, "launched")) &&
            !(sscanf(t, "payload %23[^: ]: %15s", slug, what) == 2 && !strcmp(what, "started"))) continue;
        if (n == max) { memmove(out, out + 1, sizeof *out * (size_t)(max - 1)); n--; }
        memcpy(out[n].slug, slug, sizeof slug); out[n++].tod = h * 3600 + m * 60 + s;
    }
    fclose(f); return n;
}
int fs_launches_read(const char *root, struct fs_launch *out, int max) {
    char p[256]; snprintf(p, sizeof p, "%s/phoned/phoned.log.1", root); int n = launches_in(p, out, max, 0);
    snprintf(p, sizeof p, "%s/phoned/phoned.log", root); return launches_in(p, out, max, n);
}

static struct { int pid; int64_t start_us; char slug[24]; } K[FS_LAUNCHES]; static int nk;   // (one caller: the worker)
void fs_forget(void) { nk = 0; }
static const char *known(const struct proc *p) {
    for (int i = 0; i < nk; i++) if (K[i].pid == p->pid && K[i].start_us == p->start_us) return K[i].slug;
    return NULL;
}
static int app_of(const struct fs_app *apps, int n, const char *slug) {
    for (int a = 0; a < n && a < FS_APPS; a++) if (!strcmp(apps[a].slug, slug)) return a;
    return -1;
}
static int near_tod(int tod, int64_t start) {           // the log has local time: zones differ by whole quarters of an hour
    int d = (int)((tod - start % 900 + 900) % 900); return d <= 1 || d >= 899;
}
// Launch i of the burst was pid base + i? How many of them run, -1: something contradicts it. One that does not run is fine
// (it stopped, or a newer build replaced it), but whatever runs must be a payload of that second, with that app's token.
static int fits_base(const struct proc *P, int n, const struct fs_app *apps, int napps, const struct fs_launch *l, int nl, int base, int self, int from, int to) {
    int hit = 0;
    for (int i = 0; i < nl; i++) if (base + i >= from && base + i < to) for (int k = 0; k < n; k++) {
        if (P[k].pid != base + i) continue;
        int a = app_of(apps, napps, l[i].slug); struct proc t = P[k]; t.app = -1;
        if (a >= 0 && apps[a].owner - t.start > BURST_S) return -1;
        if (strcmp(t.comm, "payload.elf") || !near_tod(l[i].tod, t.start) || (a >= 0 && !fits(&t, &apps[a])) ||
            (t.pid == self) != !strcmp(l[i].slug, "fruitstats")) return -1;
        hit++;
    }
    return hit;
}
int fs_learn(const void *buf, size_t len, const struct fs_app *apps, int napps, const struct fs_launch *la, int nla, int self) {
    static struct proc P[PROCS]; int n = parse(buf, len, P), kept = 0;
    for (int i = 0; i < nk; i++) for (int k = 0; k < n; k++)                       // (what ended is forgotten)
        if (P[k].pid == K[i].pid && P[k].start_us == K[i].start_us) { K[kept++] = K[i]; break; }
    nk = kept;
    for (int from = 0, to; from < nla; from = to) {
        for (to = from + 1; to < nla && la[to].tod - la[to - 1].tod >= 0 && la[to].tod - la[to - 1].tod <= 2;) to++;   // a burst
        const struct fs_launch *l = la + from; int nl = to - from, best = 2, at = 0, tie = 0;   // (under 3 running: the tokens' business)
        if (nl < 3) continue;
        for (int k = 0; k < n; k++) for (int i = 0; i < nl; i++) {                 // every base that puts a launch on a process
            int base = P[k].pid - i, h; if (base <= 0 || strcmp(P[k].comm, "payload.elf") || (at && base == at)) continue;
            h = fits_base(P, n, apps, napps, l, nl, base, self, 0, INT32_MAX);
            if (h > best) { best = h; at = base; tie = 0; } else if (at && h == best) tie = 1;
        }
        if (!at || tie) continue;
        // a payload of somebody else's in those seconds took a pid of its own, so "each launch is the next pid" is off
        int64_t lo = INT64_MAX, hi = 0; int other = 0;
        for (int k = 0; k < n; k++) if (P[k].pid >= at && P[k].pid < at + nl) { if (P[k].start < lo) lo = P[k].start; if (P[k].start > hi) hi = P[k].start; }
        for (int k = 0; k < n; k++) other |= (P[k].pid < at || P[k].pid >= at + nl) && !strcmp(P[k].comm, "payload.elf") && P[k].start >= lo - 1 && P[k].start <= hi + 1;
        if (other) continue;
        // Stretch by stretch of pids without a hole. A hole may be a launch that ended, or a stranger that did: then what is
        // beside it belongs a place or more over. A stretch that would fit there as well is left out, unless nothing is missing.
        static int idx[FS_LAUNCHES]; int holes = 0;
        for (int i = 0; i < nl; i++) { idx[i] = 0; for (int k = 0; k < n; k++) if (P[k].pid == at + i) idx[i] = 1;
            int a = app_of(apps, napps, l[i].slug), moved = 0;                     // (a newer run of it, outside the burst, explains a hole)
            for (int k = 0; k < n && a >= 0; k++) moved |= (P[k].pid < at || P[k].pid >= at + nl) && fits(&P[k], &apps[a]);
            holes += !idx[i] && !moved; }
        for (int i = 0, e; holes && i < nl; i = e) {
            for (e = i + 1; e < nl && idx[e] == idx[i];) e++;
            if (!idx[i]) continue;
            for (int d = -3; d <= 3; d++) if (d && i + d >= 0 && e + d <= nl && fits_base(P, n, apps, napps, l, nl, at - d, self, at + i, at + e) == e - i)
                for (int j = i; j < e; j++) idx[j] = 0;
        }
        for (int i = 0; i < nl; i++) if (idx[i]) for (int k = 0; k < n; k++)
            if (P[k].pid == at + i && !known(&P[k]) && nk < FS_LAUNCHES) {
                K[nk].pid = P[k].pid; K[nk].start_us = P[k].start_us; memcpy(K[nk].slug, l[i].slug, sizeof K[nk].slug); nk++;
            }
    }
    return nk;
}

void fs_list_make(struct fs_list *l, const void *buf, size_t len, const struct fs_app *apps, int napps,
                  int host_pid, int self_pid, int64_t now) {
    static struct proc P[PROCS]; int n = parse(buf, len, P);   // (one caller: the worker)
    l->n = l->total = 0;
    for (int i = 0; i < n; i++) if (P[i].pid == host_pid && host_pid) P[i].app = -2;   // phoned says its pid itself
    for (int i = 0; i < n; i++) if (P[i].pid == self_pid && self_pid)                  // and we know which one we are
        for (int a = 0; a < napps && a < FS_APPS; a++) if (!strcmp(apps[a].slug, "fruitstats")) P[i].app = a;
    for (int i = 0; i < n; i++) {                       // the ones told apart by phoned's log
        const char *slug = P[i].app == -1 ? known(&P[i]) : NULL; int a = slug ? app_of(apps, napps, slug) : -1, taken = 0;
        for (int k = 0; k < n; k++) taken |= a >= 0 && P[k].app == a;
        if (a >= 0 && !taken) P[i].app = a;
    }
    int owner[FS_APPS];
    for (int a = 0; a < napps && a < FS_APPS; a++) {    // the one process that fits, or none
        owner[a] = -1; int k = 0, done = 0;
        for (int i = 0; i < n; i++) done |= P[i].app == a;
        if (done) continue;
        for (int i = 0; i < n; i++) if (fits(&P[i], &apps[a])) { owner[a] = i; k++; }
        if (k != 1) owner[a] = -1;
    }
    for (int a = 0; a < napps && a < FS_APPS; a++) {    // and it must fit no other app
        if (owner[a] < 0) continue;
        int k = 0; for (int c = 0; c < napps && c < FS_APPS; c++) { struct proc t = P[owner[a]]; t.app = -1; k += fits(&t, &apps[c]); }
        if (k == 1 && strcmp(apps[a].slug, "fruitstats")) P[owner[a]].app = a;
    }
    for (int i = 0; i < n; i++) if (P[i].app >= 0) put(l, FS_APP, &P[i], apps[P[i].app].name, self_pid, now);
    for (int i = 0; i < n; i++) if (!strcmp(P[i].comm, "eboot.bin")) put(l, FS_GAME, &P[i], "Game", self_pid, now);
    for (int nameless = 0; nameless < 2; nameless++) for (int i = 0; i < n; i++) {
        const char *c = P[i].comm, *dot = strrchr(c, '.');
        if (P[i].app == -2) { if (!nameless) put(l, FS_PAYLOAD, &P[i], "FruitBasket system", self_pid, now); continue; }
        if (P[i].app >= 0 || !dot || strcmp(dot, ".elf") || is_system(c)) continue;
        const char *k = known(&P[i]);                   // (a payload of FruitBasket's, such as audiod)
        if ((!k && !strcmp(c, "payload.elf")) != nameless) continue;
        put(l, FS_PAYLOAD, &P[i], nameless ? "" : k ? k : c, self_pid, now);
    }
}
