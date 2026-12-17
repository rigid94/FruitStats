#include "testkit.h"
#include "gamemem.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#define NOW 1800000000LL
static unsigned char B[300 * 1100]; static size_t N; static int Z = 1096;
static struct fs_list L;
static void add(int pid, const char *c, int64_t start, int64_t pages) { N += rec(B + N, Z, pid, c, start, pages); }
static const struct fs_row *row(int pid) { for (int i = 0; i < L.n; i++) if (L.row[i].pid == pid) return &L.row[i]; return NULL; }
static const char *name(int pid) { const struct fs_row *r = row(pid); return r ? r->name : "(not listed)"; }
#define IS(pid, want) CHECK(!strcmp(name(pid), want), "pid %d is '%s'", pid, name(pid))

// an app as client.c makes it: its token at `us` of second s from pid, its file written 2 ms later
static struct fs_app app(const char *slug, const char *nm, int pid, int64_t s, int us, int ns_known) {
    struct fs_app a = {0}; snprintf(a.slug, sizeof a.slug, "%s", slug); snprintf(a.name, sizeof a.name, "%s", nm);
    a.token = (uint32_t)((uint64_t)s * 1000003u ^ (uint64_t)us ^ ((uint64_t)(uint32_t)pid << 16)); a.has_token = 1;
    int64_t w = s * 1000000 + us + 2000; a.owner = w / 1000000; a.owner_ns = ns_known ? (int32_t)(w % 1000000) * 1000 + 1 : 0;
    return a;
}
static void addu(int pid, const char *c, int64_t start, int64_t us, int64_t pages) { add(pid, c, start, pages); memcpy(B + N - (size_t)Z + KP_START + 8, &us, 8); }

static void naming(void) {
    struct fs_app A[] = { app("fruitdabs", "FruitDabs", 30, NOW - 100, 400000, 1), app("discord", "Fruitcord", 31, NOW - 200, 999500, 1),
                          app("gone", "Not running", 77, NOW - 100, 500000, 1), { "noowner", "No owner", "", 0, 0, 0, 0 }, app("fruitstats", "FruitStats", 900, NOW - 50, 1, 1) };
    for (Z = 1088; Z <= 1096; Z += 8) {
        N = 0;
        add(10, "SceShellCore", NOW - 5000, 100); add(11, "SceSysCore.elf", NOW - 5000, 100); add(12, "AgcCompositor.elf", NOW - 5000, 1);
        add(21, "payload.elf", NOW - 3000, 64); add(20, "ftpsrv.elf", NOW - 4000, 64); add(22, "phoned.elf", NOW - 2999, 640);
        addu(30, "payload.elf", NOW - 101, 900000, 1280); addu(31, "payload.elf", NOW - 200, 950000, 64);
        add(34, "payload.elf", NOW - 51, 64); add(900, "payload.elf", NOW - 51, 64);
        add(40, "eboot.bin", NOW - 60, 524288);
        fs_list_make(&L, B, N, A, 5, 22, 900, NOW);
        IS(30, "FruitDabs"); IS(31, "Fruitcord"); IS(21, ""); IS(20, "ftpsrv.elf"); IS(22, "FruitBasket system");
        IS(900, "FruitStats"); IS(34, ""); IS(40, "Game"); IS(10, "(not listed)"); IS(11, "(not listed)"); IS(12, "(not listed)");
        CHECK(L.n == 8 && L.total == 8, "%d rows", L.n); CHECK(row(900) && row(900)->self && row(30) && !row(30)->self, "self");
        CHECK(row(30) && row(30)->mem_mb == 20 && row(30)->run_s == 101, "%d MB", row(30) ? row(30)->mem_mb : 0);
        CHECK(row(40) && row(40)->mem_mb == 8192, "game memory");
        CHECK(L.row[0].kind == FS_APP && L.row[3].kind == FS_GAME && L.row[4].name[0] && !L.row[L.n - 1].name[0], "order: apps, the game, named, nameless");
    }
}
// the console's own start of 2026-12-17: twelve payloads within two seconds, pids in a row, two of them already replaced
static void boot_crowd(void) {
    enum { K = 12 }; static const int pid[K] = { 114, 115, 116, 118, 119, 120, 121, 122, 123, 124, 125, 126 };
    for (int seed = 0; seed < 200; seed++) {
        struct fs_app A[K + 1]; int n = 0; char nm[K][16]; N = 0; Z = 1096; srand((unsigned)seed);
        int64_t t = (NOW - 1000) * 1000000 + rand() % 1000000;
        for (int i = 0; i < K; i++) {
            t += 60000 + rand() % 60000; addu(pid[i], "payload.elf", t / 1000000, t % 1000000, 64);
            int64_t made = t + 20000 + rand() % 900000; snprintf(nm[i], 16, "app%d", i);
            if (i != 1) A[n++] = app(nm[i], nm[i], pid[i], made / 1000000, (int)(made % 1000000), 1);    // (115 is no app: audiod)
        }
        A[n++] = app("stale", "stale", 117, t / 1000000, (int)(t % 1000000), 1);
        fs_list_make(&L, B, N, A, n, 0, 1, NOW);
        for (int i = 0; i < K; i++) { const char *g = name(pid[i]); CHECK(!strcmp(g, i == 1 ? "" : nm[i]) , "seed %d pid %d is '%s'", seed, pid[i], g); }
        // a disk that keeps whole seconds only: fewer names, and never a wrong one
        for (int a = 0; a < n; a++) A[a].owner_ns = 0;
        fs_list_make(&L, B, N, A, n - 1, 0, 1, NOW);
        for (int i = 0; i < K; i++) { const char *g = name(pid[i]); CHECK(!*g || (i != 1 && !strcmp(g, nm[i])), "seed %d, seconds: pid %d is '%s'", seed, pid[i], g); }
    }
}
// The console's boot of 2026-12-17: pids and starts from the probe, tokens from the owner files, order from phoned's log
static const struct { const char *slug; int pid; int64_t start, owner; uint32_t token; } REAL[] = {   // in launch order, pids 113 to 126
    { "fruitdabs", 0, 0, 0, 0 }, { "fruitbasket", 114, 1797485660, 1797485660, 0xffd52ee7 }, { "audiod", 115, 1797485660, 0, 0 },
    { "digamma", 116, 1797485660, 1797485661, 0xffcf9c7b }, { "fruityfish", 0, 0, 0, 0 }, { "fruitslice", 118, 1797485660, 1797485661, 0xffc8a4e1 },
    { "discord", 119, 1797485661, 1797485661, 0xffcac716 }, { "fruitsurf", 120, 1797485661, 1797485661, 0xffc98f7b }, { "fruitscape", 121, 1797485661, 1797485661, 0xffce4859 },
    { "fruittube", 122, 1797485661, 1797485662, 0xffb39ced }, { "fruitchess", 123, 1797485661, 1797485662, 0xffb32e84 }, { "freebies", 124, 1797485661, 1797485662, 0xffb76799 },
    { "pedswap", 125, 1797485661, 1797485662, 0xffb0f782 }, { "digammarn", 126, 1797485662, 1797485662, 0xffbf5a43 } };
#define NREAL ((int)(sizeof REAL / sizeof REAL[0]))
static const int TOD[NREAL] = { 2060, 2060, 2060, 2060, 2060, 2060, 2061, 2061, 2061, 2061, 2061, 2061, 2061, 2062 };
static void real_boot(void) {
    int got = 0, of = 0;
    for (int dead = -1; dead < NREAL; dead++) {         // all alive, then each one stopped with its owner file left behind
        struct fs_app A[FS_APPS]; struct fs_launch la[NREAL]; int n = 0; N = 0; Z = 1096; fs_forget();
        for (int i = 0; i < NREAL; i++) {
            memset(&la[i], 0, sizeof la[i]); snprintf(la[i].slug, sizeof la[i].slug, "%s", REAL[i].slug); la[i].tod = TOD[i];
            if (REAL[i].pid && i != dead) add(REAL[i].pid, "payload.elf", REAL[i].start, 64);
            if (!REAL[i].token) continue;
            memset(&A[n], 0, sizeof A[n]); snprintf(A[n].slug, sizeof A[n].slug, "%s", REAL[i].slug); snprintf(A[n].name, sizeof A[n].name, "%s", REAL[i].slug);
            A[n].owner = REAL[i].owner; A[n].token = REAL[i].token; A[n++].has_token = 1;
        }
        A[n++] = app("fruitdabs", "fruitdabs", 309, 1797491566, 300000, 0); A[n++] = app("fruityfish", "fruityfish", 184, 1797486910, 900000, 0);
        add(309, "payload.elf", 1797491566, 64); add(184, "payload.elf", 1797486910, 64); add(94, "payload.elf", 1797485626, 64); add(95, "payload.elf", 1797485629, 64);
        fs_learn(B, N, A, n, la, NREAL, 1); fs_list_make(&L, B, N, A, n, 0, 1, 1797492000);
        for (int i = 0; i < NREAL; i++) if (REAL[i].pid && i != dead) { if (dead < 0) IS(REAL[i].pid, REAL[i].slug); else { const char *g = name(REAL[i].pid); CHECK(!*g || !strcmp(g, REAL[i].slug), "%s stopped: pid %d is %s", REAL[dead].slug, REAL[i].pid, g); got += *g != 0; of++; } }
        IS(309, "fruitdabs"); IS(184, "fruityfish"); IS(94, ""); IS(95, "");
        fs_learn(B, N, A, n, NULL, 0, 1); fs_list_make(&L, B, N, A, n, 0, 1, 1797492000); if (dead < 0) IS(126, "digammarn");   // the log is gone: still known
        N = 0; add(126, "payload.elf", 1797499999, 64); fs_list_make(&L, B, N, A, n, 0, 1, 1797500000); IS(126, "");      // the pid used again by something else
    }
    printf("  the real boot with one app stopped: %d of %d named, none wrongly\n", got, of);
}
// Made-up boots: any number stopped or replaced, strangers in between, FruitStats among them. A name is right or missing.
static void many_boots(void) {
    int named = 0, could = 0, strangers = 0, full = 0, right = 0, wrong[3] = { 0, 0, 0 }, badboots = 0;
    for (int seed = 0; seed < 4000; seed++) {
        enum { K = 16 }; struct fs_app A[K]; struct fs_launch la[K]; char nm[K][16]; int pid[K], alive[K]; N = 0; Z = 1096; srand((unsigned)seed); fs_forget();
        int bad = 0, next = 100 + rand() % 3000, odd = seed % 4 == 3, self = 1, all = seed % 4 == 0; int64_t t = (NOW - 5000 + rand() % 900) * 1000000 + rand() % 1000000;
        for (int i = 0; i < K; i++) {
            t += 40000 + rand() % 150000; if (odd && rand() % 8 == 0) { if (seed % 8 == 3 || rand() % 2) addu(next, "payload.elf", t / 1000000, t % 1000000, 1); next++; strangers++; }
            snprintf(nm[i], 16, "%s", ""); snprintf(nm[i], 16, i == 9 ? "fruitstats" : "app%d", i); pid[i] = next++; alive[i] = i == 9 || all || rand() % 6 != 0; if (i == 9) self = pid[i];
            int64_t made = t + 15000 + rand() % 800000; A[i] = app(nm[i], nm[i], pid[i], made / 1000000, (int)(made % 1000000), 0);
            memset(&la[i], 0, sizeof la[i]); memcpy(la[i].slug, nm[i], 16); la[i].tod = (int)((t + 30000) / 1000000 % 86400 + 86400 - 5 * 3600) % 86400;
            if (alive[i]) addu(pid[i], "payload.elf", t / 1000000, t % 1000000, 64);
        }
        fs_learn(B, N, A, K, la, K, self); fs_list_make(&L, B, N, A, K, 0, self, NOW);
        for (int i = 0; i < K; i++) if (alive[i]) { could += !odd; named += !odd && *name(pid[i]); }
        for (int r = 0; r < L.n; r++) for (int i = 0; i < K; i++) if (!strcmp(L.row[r].name, nm[i])) { right++; if (L.row[r].pid != pid[i]) { wrong[seed % 4 == 3 ? 1 + (seed % 8 == 7) : 0]++; bad |= 1; } }
        badboots += bad;
        if (all) for (int i = 0; i < K; i++) full += !*name(pid[i]);
    }
    CHECK(full == 0, "%d without a name with everything running", full); CHECK(named > could * 80 / 100, "%d of %d named", named, could); CHECK(strangers > 500, "%d", strangers);
    printf("  made-up boots: %d of %d apps named; wrong names: %d normal, %d with strangers running, %d with strangers gone (%d of 4000 boots)\n", named, could, wrong[0], wrong[1], wrong[2], badboots);
    // (a stranger in the middle of the burst while apps of it have ended too: 12 of those 1000 boots still go wrong)
    CHECK(wrong[0] == 0 && badboots <= 12, "wrong names");
}
static void put(const char *p, const char *s) { FILE *f = fopen(p, "w"); if (!f) { perror(p); exit(1); } fputs(s, f); fclose(f); }
static void launch_log(const char *d) {
    char p[128]; struct fs_launch la[4]; snprintf(p, sizeof p, "%s/phoned/phoned.log.1", d);
    put(p, "00:00:01 app old: launched (1 of 3)\n00:34:17 ---- FruitBasket 0.3.1 phoned 0.3.1 start (protocol 3, 3 framework files, 4981440 bytes)\n00:34:20 app fruitdabs: launched (1 of 3)\n00:34:20 payload audiod: started (once a boot)\n");
    snprintf(p, sizeof p, "%s/phoned/phoned.log", d);
    put(p, "00:34:21 app bad: launch failed\n00:34:21 app digamma ready (screen complete)\njunk\n00:34:22 payload radio: started for game 129\n");
    int n = fs_launches_read(d, la, 4); CHECK(n == 3 && !strcmp(la[0].slug, "fruitdabs") && la[0].tod == 2060 && !strcmp(la[1].slug, "audiod") && !strcmp(la[2].slug, "radio"), "%d", n);
    n = fs_launches_read(d, la, 2); CHECK(n == 2 && !strcmp(la[1].slug, "radio"), "the newest are kept"); CHECK(fs_launches_read("/nonexistent", la, 4) == 0, "no log");
}
// GTA VI on the console, 2026-12-17: the real map, and the blocks run 2 of the probe listed
static void real_game(void) {
    static unsigned char m[200000]; FILE *f = fopen("probe/results/2026-12-17-game-map.bin", "rb"); CHECK(f, "run from the app's folder"); if (!f) return;
    size_t n = fread(m, 1, sizeof m, f); fclose(f); struct fs_game_mem g; int64_t pool = 0x309580000;
    struct fs_block b[] = { { 0, 0x55c20000 }, { 0x55c20000, 0x59be0000 }, { 0x59be0000, 0x153a00000 }, { 0x153a00000, 0x153c00000 }, { 0x153c00000, 0x155000000 },
                            { 0x155000000, 0x182800000 }, { 0x182800000, 0x308800000 }, { 0x308800000, 0x309500000 }, { 0x309500000, 0x309580000 } };
    CHECK(!fs_game_mem(&g, m, n, b, 9, pool) && g.total_mb == 12801 && g.direct_mb == 12438 && g.mapped_mb == 5969 && g.rest_mb == 364, "%d = %d (%d) + %d", g.total_mb, g.direct_mb, g.mapped_mb, g.rest_mb);
    CHECK(fs_game_mem(&g, m, n, b, 4, pool) && fs_game_mem(&g, m, n - 1, b, 9, pool) && fs_game_mem(&g, m, 0, b, 9, pool) && fs_game_mem(&g, m, n, b, 9, pool / 2) && fs_game_mem(&g, m, n, b, 0, pool), "what doesn't fit is refused");
    for (int seed = 0; seed < 300; seed++) { static unsigned char x[200000]; srand((unsigned)seed); memcpy(x, m, n); for (int i = 0; i < 40; i++) x[(size_t)rand() % n] = (unsigned char)rand(); fs_game_mem(&g, x, n - (size_t)rand() % 5000, b, 9, pool); }
}
static void broken(void) {
    Z = 1096; N = 0; fs_list_make(&L, B, 0, NULL, 0, 0, 1, NOW); CHECK(L.n == 0, "nothing");
    add(1, "a.elf", NOW, 1); add(2, "b.elf", NOW, 1); fs_list_make(&L, B, N - 1, NULL, 0, 0, 1, NOW); CHECK(L.n == 1, "the cut record is left out: %d", L.n);
    int32_t z = 0; memcpy(B + Z, &z, 4); fs_list_make(&L, B, N, NULL, 0, 0, 1, NOW); CHECK(L.n == 1, "size 0 ends it");
    z = -8; memcpy(B + Z, &z, 4); fs_list_make(&L, B, N, NULL, 0, 0, 1, NOW); CHECK(L.n == 1, "a negative size ends it");
    unsigned char *e = malloc(N); memcpy(e, B, N); z = 1 << 30; memcpy(e + Z, &z, 4); fs_list_make(&L, e, N, NULL, 0, 0, 1, NOW); CHECK(L.n == 1, "a huge size ends it"); free(e);
    N = 0; for (int i = 1; i <= 200; i++) add(i, "many.elf", NOW + 10, -5);
    fs_list_make(&L, B, N, NULL, 0, 0, 1, NOW); CHECK(L.n == FS_ROWS && L.total == 200, "%d of %d", L.n, L.total);
    CHECK(L.row[0].mem_mb == -1 && L.row[0].run_s == -1, "a start in the future and bad pages are unknown");
    N = 0; add(5, "", NOW, 1); memset(B + KP_COMM, 'x', 20); fs_list_make(&L, B, N, NULL, 0, 0, 1, NOW); CHECK(L.n == 0, "a name without an end");
}
static void files(void) {
    char d[] = "/tmp/fsXXXXXX", p[128]; if (!mkdtemp(d)) exit(1);
    struct fs_app A[FS_APPS]; CHECK(fs_apps_read(d, A, FS_APPS) == 0 && fs_host_pid(d) == 0, "no FruitBasket");
    static const char *const sub[] = { "phoned", "apps", "apps/fruitdabs" };
    for (int i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%s", d, sub[i]); mkdir(p, 0700); }
    snprintf(p, sizeof p, "%s/phoned/owner", d); put(p, "phoned 123-456.789"); CHECK(fs_host_pid(d) == 123, "%d", fs_host_pid(d)); put(p, "junk"); CHECK(fs_host_pid(d) == 0, "junk");
    snprintf(p, sizeof p, "%s/phoned/apps", d); put(p, "fruitdabs\tFruitDabs\t2.0\nnew\tNew App\t0.1\n\tnoslug\t1\n../up\tBad\t1\nplain line\n");
    snprintf(p, sizeof p, "%s/apps/fruitdabs/owner", d); put(p, "0badf00d"); struct utimbuf u = { NOW, NOW }; utime(p, &u);
    int n = fs_apps_read(d, A, FS_APPS); CHECK(n == 2 && !strcmp(A[0].name, "FruitDabs") && A[0].owner == NOW && A[0].has_token && A[0].token == 0x0badf00d && !strcmp(A[0].version, "2.0") && A[1].owner == 0 && !A[1].has_token, "%d", n);
    put(p, "not a token"); fs_apps_read(d, A, FS_APPS); CHECK(!A[0].has_token, "junk is no token");
    launch_log(d);
    snprintf(p, sizeof p, "rm -rf %s", d); (void)!system(p);
}
int main(void) { naming(); boot_crowd(); real_boot(); many_boots(); real_game(); broken(); files(); return REPORT("procs"); }
