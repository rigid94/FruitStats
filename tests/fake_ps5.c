// fake_ps5.c - see testkit.h
#include "testkit.h"
#include <string.h>
#include <unistd.h>
struct fake F;
static int cpu_temp(int *c) { while (F.hang) usleep(1000); F.calls_fast++; *c = F.cpu; return F.rc_cpu; }
static int soc_temp(int *c) { *c = F.soc; return F.rc_soc; }
static int fan(unsigned *d) { *d = F.duty; return F.rc_fan; }
static int power(uint32_t w[32]) { F.calls_power++; for (int i = 0; i < 8; i++) { w[i * 3] = F.mw[i]; w[i * 3 + 1] = 1000; w[i * 3 + 2] = F.mw[i]; } return F.rc_power; }
static int game(void *b, size_t cap, int *pid) { *pid = F.game; return 0; }
static int map(int pid, void *b, size_t cap, size_t *n) { F.calls_map++; if (F.rc_map || pid != F.game) return -1; *n = (size_t)F.nmap * 144; memcpy(b, F.map, *n); return 0; }
static int pool(int64_t *z) { *z = F.pool; return 0; }
static int block(int64_t at, struct fs_block *b) { for (int i = 0; i < F.nblk; i++) if (F.blk[i].end > at) { *b = F.blk[i]; return 0; } return -1; }
void fake_map(int type, int64_t off, int64_t mb, int pages) {
    unsigned char *r = F.map + 144 * F.nmap; int32_t z = 144; int64_t s = (1LL << 36) * ++F.nmap, e = s + (mb << 20); off <<= 20;
    memset(r, 0, 144); memcpy(r, &z, 4); memcpy(r + 4, &type, 4); memcpy(r + 8, &s, 8); memcpy(r + 16, &e, 8); memcpy(r + 24, &off, 8); memcpy(r + 48, &pages, 4);
}
static int threads(struct fs_thread *o, int cap, int *n) {
    F.calls_threads++; if (F.rc_threads) return F.rc_threads;
    int total = F.nthreads; *n = total; if (total > cap) return 0;
    for (int i = 0; i < total; i++) {
        memset(&o[i], 0, sizeof o[i]); o[i].tid = F.tid0 + (uint32_t)i;
        int l = i - 50; if (l < 0 || l >= F.lanes) continue;            // (the idle threads sit in the middle)
        o[i].user_s = (int64_t)F.idle[l]; o[i].user_us = (int64_t)((F.idle[l] - (double)o[i].user_s) * 1e6);
    }
    return 0;
}
static int thread_name(uint32_t tid, char name[256]) {
    F.calls_names++; if (F.names_fail) return -1;
    int l = (int)(tid - F.tid0) - 50;
    if (l == 13 && l < F.lanes) strcpy(name, "SceIdleCpuRv"); else if (l == 16 && F.lanes == 16) strcpy(name, "SceIdleCpu13"); else if (l >= 0 && l < F.lanes) snprintf(name, 256, "SceIdleCpu%d", l); else strcpy(name, "worker");
    return 0;
}
static int disk(const char *p, uint64_t *t, uint64_t *f) { F.calls_disk++; if (strcmp(p, "/user")) return -1; *t = 800; *f = 300; return 0; }
static int boot(int64_t *b) { *b = F.boot; return 0; }
static int procs(void *b, size_t cap, size_t *n) { F.calls_procs++; if (F.rc_procs || F.rlen > cap) return -1; if (F.rlen) memcpy(b, F.recs, F.rlen); *n = F.rlen; return 0; }
static double mono(void) { return F.t; }
static int64_t wall(void) { return F.wall; }
static void sleep_ms(int ms) { usleep((useconds_t)ms * 10); }
void fake_reset(struct fs_ops *o, const char *root) {
    memset(&F, 0, sizeof F);
    F.t = 1000; F.wall = 1800000000; F.boot = F.wall - 3600; F.cpu = 50; F.soc = 48; F.duty = 512;
    F.mw[0] = 90000; F.mw[1] = 20000; F.mw[2] = 85585;
    // a game holding 10000 of 12288 MB, 4000 of it mapped twice and 5000 not at all, and 240 MB besides
    F.game = 40; F.pool = 12288LL << 20; F.nblk = 3; F.blk[0] = (struct fs_block){ 0, 3000LL << 20 }; F.blk[1] = (struct fs_block){ 3000LL << 20, 10000LL << 20 }; F.blk[2] = (struct fs_block){ 1LL << 40, 2LL << 40 };
    fake_map(4, 0, 5000, 0); fake_map(4, 1000, 4000, 0); fake_map(1, 0, 900, 15360);
    F.lanes = 16; F.nthreads = 1438; F.tid0 = 100000;
    *o = (struct fs_ops){ cpu_temp, soc_temp, fan, power, game, map, pool, block, threads, thread_name, disk, boot, procs, mono, wall, sleep_ms, root, 900 };
}
void fake_run(double s) {
    for (double left = s; left > 0.001; left -= 0.2) {
        F.t += 0.2; for (int l = 0; l < FS_LANES; l++) F.idle[l] += 0.2 * (1 - F.busy[l]);
        fs_step();
    }
}
size_t rec(unsigned char *b, int size, int pid, const char *comm, int64_t start, int64_t pages) {
    int32_t s = size, p = pid; memset(b, 0, (size_t)size); memcpy(b, &s, 4); memcpy(b + KP_PID, &p, 4);
    memcpy(b + KP_START, &start, 8); memcpy(b + KP_RSS, &pages, 8); strncpy((char *)b + KP_COMM, comm, 19);
    return (size_t)size;
}
