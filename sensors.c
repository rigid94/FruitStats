// sensors.c - see sensors.h. The worker calls fs_step() a few times a second; each reading has its own period. No lock is
// held while a console call runs, so a call that never returns stops the readings and nothing else.
#include "sensors.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ALERT_ROW 3             // readings in a row at or over the limit
#define ALERT_EVERY_S 600.0
#define NAME_SCANS 3            // looks through the thread names for the idle threads before CPU load is given up
#define PROC_BUF (512 * 1024)
#define MAP_BUF (2 << 20)       // the game's memory map (150 KB for GTA VI)

static struct fs_ops O;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct fs_view V;                                // under lock, as the history and the alert
static struct fs_point hist[FS_HISTORY];
static int64_t hist_slot;                               // the newest slot's number (time / FS_SLOT_S), -1: none
static int al_on, al_limit, al_row, al_fired;
static double al_last;

static int mode, stopping, woken;                       // atomics
static int64_t busy_since;                              // atomic: ms when the running call started, 0: none

static double due_fast, due_load, due_list, due_disk, due_mem;   // the worker's own from here on
static struct fs_thread *threads;
static void *procbuf, *mapbuf;
#define IDLES (FS_LANES + 1)    // the last: SceIdleCpuRv, which runs on lane 13 beside (or in place of) SceIdleCpu13
#define RV_LANE 13
static uint32_t idle_tid[IDLES];
static double idle_was[IDLES], load_at;
static int lanes_known, scans;
static double learn_at; static int learned;           // when phoned's log is worth another look

#define CALL(op, ...) (O.op ? (__atomic_store_n(&busy_since, (int64_t)(O.mono() * 1000) + 1, __ATOMIC_SEQ_CST), \
                               call_end(O.op(__VA_ARGS__))) : -1)
static int call_end(int rc) { __atomic_store_n(&busy_since, 0, __ATOMIC_SEQ_CST); return rc; }

void fs_init(const struct fs_ops *ops) {
    O = *ops;
    pthread_mutex_lock(&lock);
    memset(&V, 0, sizeof V);
    V.cpu_c = V.soc_c = V.fan_pct = V.load_pct = V.gpu_mw = V.cpu_mw = V.mem_game_mb = FS_NONE;
    V.uptime_s = FS_NONE;
    for (int i = 0; i < FS_HISTORY; i++) hist[i] = (struct fs_point){ FS_NONE, FS_NONE, FS_NONE };
    hist_slot = -1; al_on = al_row = al_fired = 0; al_limit = 85; al_last = -ALERT_EVERY_S;
    pthread_mutex_unlock(&lock);
    due_fast = due_load = due_list = due_disk = due_mem = 0; __atomic_store_n(&woken, 0, __ATOMIC_SEQ_CST);
    memset(idle_tid, 0, sizeof idle_tid); load_at = 0; lanes_known = scans = 0;
    learn_at = O.mono() + 60; learned = 0; fs_forget();
    __atomic_store_n(&mode, FS_HIDDEN, __ATOMIC_SEQ_CST);
    __atomic_store_n(&stopping, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&busy_since, 0, __ATOMIC_SEQ_CST);
}

// ---- history and alert (lock held) ----
static void hist_put(double now, int cpu, int soc, int fan) {
    int64_t slot = (int64_t)(now / FS_SLOT_S);
    if (hist_slot >= 0 && slot < hist_slot) return;     // (a clock that went back: keep what there is)
    if (hist_slot < 0 || slot - hist_slot >= FS_HISTORY) {
        for (int i = 0; i < FS_HISTORY; i++) hist[i] = (struct fs_point){ FS_NONE, FS_NONE, FS_NONE };
    } else for (int64_t s = hist_slot + 1; s <= slot; s++) hist[s % FS_HISTORY] = (struct fs_point){ FS_NONE, FS_NONE, FS_NONE };
    struct fs_point *p = &hist[slot % FS_HISTORY];
    if (cpu != FS_NONE) p->cpu = (int16_t)cpu;          // (the slot's latest good reading)
    if (soc != FS_NONE) p->soc = (int16_t)soc;
    if (fan != FS_NONE) p->fan = (int16_t)fan;
    hist_slot = slot;
}
int fs_history(struct fs_point *out, int n) {
    if (n > FS_HISTORY) n = FS_HISTORY;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < n; i++) {
        int64_t s = hist_slot - (n - 1 - i);
        out[i] = hist_slot < 0 || s < 0 ? (struct fs_point){ FS_NONE, FS_NONE, FS_NONE } : hist[s % FS_HISTORY];
    }
    pthread_mutex_unlock(&lock);
    return n;
}
static void alert_put(double now, int cpu, int soc) {
    int hot = cpu > soc ? cpu : soc;
    if (!al_on || hot == FS_NONE || hot < al_limit) { al_row = 0; return; }
    if (++al_row < ALERT_ROW || now - al_last < ALERT_EVERY_S) return;
    al_last = now; al_fired = hot;
}
void fs_alert_set(int on, int limit_c) {
    pthread_mutex_lock(&lock);
    if (on != al_on || limit_c != al_limit) { al_row = al_fired = 0; al_last = -ALERT_EVERY_S; }
    al_on = on; al_limit = limit_c;
    pthread_mutex_unlock(&lock);
}
int fs_alert_take(void) {
    pthread_mutex_lock(&lock); int c = al_fired; al_fired = 0; pthread_mutex_unlock(&lock);
    return c;
}

// ---- one reading each ----
static int temp_ok(int rc, int c) { return rc == 0 && c >= 1 && c <= 130 ? c : FS_NONE; }

static void read_fast(double now, int shown) {
    int c = 0, s = 0; unsigned d = 0;
    int rc = CALL(cpu_temp, &c); int cpu = temp_ok(rc, c);
    rc = CALL(soc_temp, &s);     int soc = temp_ok(rc, s);
    rc = CALL(fan, &d);          int fan = rc == 0 && d <= 1024 ? (int)((d * 100 + 512) / 1024) : FS_NONE;
    int gpu_mw = FS_NONE, cpu_mw = FS_NONE;
    if (shown) {
        uint32_t w[32]; memset(w, 0, sizeof w);
        if (CALL(power, w) == 0) {                      // (a rail without a voltage isn't there)
            if (w[0] <= 400000 && w[1] > 0 && w[1] <= 3000) gpu_mw = (int)w[0];
            if (w[3] <= 400000 && w[4] > 0 && w[4] <= 3000) cpu_mw = (int)w[3];
        }
    }
    pthread_mutex_lock(&lock);
    V.cpu_c = cpu; V.soc_c = soc; V.fan_pct = fan; V.at = now;
    if (shown) { V.gpu_mw = gpu_mw; V.cpu_mw = cpu_mw; }
    hist_put(now, cpu, soc, fan); alert_put(now, cpu, soc);
    pthread_mutex_unlock(&lock);
}

static int idle_lane(const char *name) {
    if (strncmp(name, "SceIdleCpu", 10)) return -1;
    const char *p = name + 10;
    if (!strcmp(p, "Rv")) return FS_LANES;
    if (*p < '0' || *p > '9') return -1;
    char *e; long n = strtol(p, &e, 10);
    return *e || n >= FS_LANES ? -1 : (int)n;
}
static double run_s(const struct fs_thread *t) {
    return (double)t->user_s + (double)t->sys_s + ((double)t->user_us + (double)t->sys_us) / 1e6;
}
static void find_lanes(int n) {                         // which threads are the idle ones: a name call a thread, so seldom
    memset(idle_tid, 0, sizeof idle_tid); lanes_known = 0; load_at = 0; scans++;
    int misses = 0;
    for (int i = 0; i < n; i++) {
        char name[256]; memset(name, 0, sizeof name);
        if (CALL(thread_name, threads[i].tid, name)) { if (++misses > 64 && !lanes_known) return; continue; }
        name[255] = 0; int l = idle_lane(name);
        if (l >= 0 && !idle_tid[l]) { idle_tid[l] = threads[i].tid; lanes_known++; }
    }
}
static void read_load(void) {
    int pct = FS_NONE, n = FS_THREADS;
    if (!O.thread_name || scans > NAME_SCANS || !threads) goto out;
    double now = O.mono();
    if (CALL(threads, threads, FS_THREADS, &n) || n <= 0 || n > FS_THREADS) { load_at = 0; goto out; }
    if (!lanes_known) { find_lanes(n); if (!lanes_known) goto out; }
    double idle[IDLES] = {0}; int seen = 0;
    for (int l = 0; l < IDLES; l++) {
        if (!idle_tid[l]) continue;
        for (int i = 0; i < n; i++) if (threads[i].tid == idle_tid[l]) { idle[l] = run_s(&threads[i]); seen++; break; }
    }
    if (seen != lanes_known) { lanes_known = 0; load_at = 0; goto out; }   // (one is gone: look again next time)
    scans = 0;
    double dt = now - load_at;
    if (load_at > 0 && dt >= 0.5 && dt <= 10) {
        double busy = 0; int k = 0;
        for (int l = 0; l < FS_LANES; l++) {
            int rv = l == RV_LANE && idle_tid[FS_LANES]; if (!idle_tid[l] && !rv) continue;
            double f = ((idle_tid[l] ? idle[l] - idle_was[l] : 0) + (rv ? idle[FS_LANES] - idle_was[FS_LANES] : 0)) / dt;
            f = f < 0 ? 0 : f > 1 ? 1 : f; busy += 1 - f; k++;
        }
        pct = (int)(busy * 100 / k + 0.5);
    }
    for (int l = 0; l < IDLES; l++) if (idle_tid[l]) idle_was[l] = idle[l];
    load_at = now;
out:
    pthread_mutex_lock(&lock); V.load_pct = pct; pthread_mutex_unlock(&lock);
}

static void read_disks(void) {
    static const char *const at[FS_DISKS] = { "/user", "/mnt/ext1", "/mnt/ext0" };
    uint64_t t[FS_DISKS] = {0}, f[FS_DISKS] = {0}; int64_t boot = 0, up = FS_NONE;
    for (int i = 0; i < FS_DISKS; i++)
        if (CALL(disk, at[i], &t[i], &f[i]) || f[i] > t[i]) t[i] = f[i] = 0;
    if (CALL(boot, &boot) == 0 && boot > 0) { up = O.wall() - boot; if (up < 0) up = FS_NONE; }
    static struct fs_app apps[FS_APPS]; const char *ver = "";   // (the worker's only)
    for (int i = 0, n = fs_apps_read(O.root, apps, FS_APPS); i < n; i++) if (!strcmp(apps[i].slug, "fruitbasket")) ver = apps[i].version;
    pthread_mutex_lock(&lock); snprintf(V.host_version, sizeof V.host_version, "%s", ver);
    for (int i = 0; i < FS_DISKS; i++) { V.disk[i].total = t[i]; V.disk[i].free_ = f[i]; }
    V.uptime_s = up;
    pthread_mutex_unlock(&lock);
}

static void read_mem(void) {
    static struct fs_block b[FS_BLOCKS]; struct fs_game_mem g; memset(&g, 0, sizeof g); int pid = -1, mb = FS_NONE;
    if (!procbuf || !mapbuf || CALL(game, procbuf, PROC_BUF, &pid) || pid < 0) goto out;
    if (!pid) { mb = 0; goto out; }
    size_t len = 0; int64_t pool = 0, at = 0; int n = 0;
    if (CALL(map, pid, mapbuf, MAP_BUF, &len) || len > MAP_BUF || CALL(pool, &pool) || pool <= 0) goto out;
    while (n < FS_BLOCKS && at < pool) {
        if (CALL(block, at, &b[n]) || b[n].start >= pool) break;   // (past the pool: other memory of the system's)
        if (b[n].start < at || b[n].end <= b[n].start) goto out;
        at = b[n++].end;
    }
    if (n < FS_BLOCKS && n && !fs_game_mem(&g, mapbuf, len, b, n, pool)) mb = g.total_mb;
out:
    pthread_mutex_lock(&lock); V.mem_game_mb = mb; V.mem = g; pthread_mutex_unlock(&lock);
}

static void read_list(double now, int show, int learn) {
    static struct fs_list l; static struct fs_app apps[FS_APPS];   // (the worker's only: too big for its stack)
    size_t len = 0;
    if (!procbuf || CALL(procs, procbuf, PROC_BUF, &len) || len > PROC_BUF) return;
    int n = fs_apps_read(O.root, apps, FS_APPS), host = fs_host_pid(O.root);
    if (learn) {                                        // (up to 4 MB of log: seldom)
        static struct fs_launch la[FS_LAUNCHES]; int k = fs_launches_read(O.root, la, FS_LAUNCHES);
        fs_learn(procbuf, len, apps, n, la, k, O.self); learn_at = now + 600;
        if (!show) return;
    }
    fs_list_make(&l, procbuf, len, apps, n, host, O.self, O.wall());
    pthread_mutex_lock(&lock);                          // (a process's own count leaves out most of what a game holds)
    for (int i = 0; i < l.n; i++) if (l.row[i].kind == FS_GAME && V.mem_game_mb != 0) l.row[i].mem_mb = V.mem_game_mb;
    V.list = l; V.list_at = now; pthread_mutex_unlock(&lock);
}

void fs_step(void) {
    int m = __atomic_load_n(&mode, __ATOMIC_SEQ_CST); double now = O.mono();
    if (__atomic_exchange_n(&woken, 0, __ATOMIC_SEQ_CST)) due_fast = 0;
    if (!threads) threads = calloc(FS_THREADS + 512, sizeof *threads);   // (spare entries past what the kernel is told)
    if (!procbuf) procbuf = malloc(PROC_BUF);
    if (!mapbuf) mapbuf = malloc(MAP_BUF);
    if (now >= due_fast) { due_fast = now + (m == FS_HIDDEN ? 10 : 1); read_fast(now, m != FS_HIDDEN); }
    // once, a minute after the start, on the phone or not: at boot phoned's log still has every launch in it
    if (!learned && now >= learn_at) { learned = 1; read_list(now, 0, 1); }
    if (m == FS_HIDDEN) { due_load = due_list = due_disk = due_mem = load_at = 0; return; }
    if (now >= due_disk) { due_disk = now + 30; read_disks(); }
    if (now >= due_mem) { read_mem(); due_mem = now + (V.mem_game_mb == FS_NONE ? 5 : 30); }   // (it hardly moves)
    if (now >= due_load) { due_load = now + 2; read_load(); }
    if (m == FS_LISTING && now >= due_list) { due_list = now + 3; read_list(now, 1, !learned || now >= learn_at); learned = 1; }
}
void fs_watch(int m) {
    if (__atomic_exchange_n(&mode, m, __ATOMIC_SEQ_CST) == FS_HIDDEN && m != FS_HIDDEN) {
        __atomic_store_n(&woken, 1, __ATOMIC_SEQ_CST);  // coming on screen: read at once, not up to 10 s later
    }
}

void fs_get(struct fs_view *v) {
    pthread_mutex_lock(&lock); *v = V; pthread_mutex_unlock(&lock);
    int64_t b = __atomic_load_n(&busy_since, __ATOMIC_SEQ_CST);
    v->stalled = b && O.mono() - (double)(b - 1) / 1000 > FS_STALL_S;
}

static void *worker(void *arg) {
    (void)arg;
    while (!__atomic_load_n(&stopping, __ATOMIC_SEQ_CST)) {
        fs_step();
        O.sleep_ms(200);
    }
    return NULL;
}
int fs_start(void) {
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 * 1024);
    int rc = pthread_create(&t, &a, worker, NULL); pthread_attr_destroy(&a);
    return rc;
}
void fs_stop(void) { __atomic_store_n(&stopping, 1, __ATOMIC_SEQ_CST); }
