// sensors_ps5.c - the only file that calls the console. Getters only. The functions are not in the SDK's headers; their
// shapes were worked out in public by ps5-payload-dev/sdk (hwinfo, ps), drakmor (ps5-hwinfo, fan_target), Marice
// (ps5-exporter), JunMoXiaoQiu (ps5-heatline) and phantomptr (ps5upload). They are looked up by name at start, so one
// that a firmware lacks costs its row and not the whole app. Link with -lkernel_sys: the fan's is in no other libkernel.
#include "sensors_ps5.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/param.h>
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/user.h>
#include <ps5/kernel.h>

_Static_assert(offsetof(struct kinfo_proc, ki_pid) == KP_PID && offsetof(struct kinfo_proc, ki_rssize) == KP_RSS &&
               offsetof(struct kinfo_proc, ki_start) == KP_START && offsetof(struct kinfo_proc, ki_comm) == KP_COMM &&
               sizeof(((struct kinfo_proc *)0)->ki_start) == 16 && PAGE_SIZE == KP_PAGE_KB * 1024, "procs.h's record");

#define LIBKERNEL 1                             // its handle in every process
#define ROOM 256                                // every answer lands in this much zeroed space, whatever its size

void *fs_ps5_sym(const char *name) { return (void *)kernel_dynlib_dlsym(getpid(), LIBKERNEL, name); }

static int (*f_cpu)(void *), (*f_soc)(int, void *), (*f_fan)(void *, void *), (*f_power)(void *),
           (*f_block)(int64_t, int, void *, size_t), (*f_threads)(void *, void *), (*f_name)(uint32_t, char *);
static uint64_t (*f_pool)(void);

static int cpu_temp(int *c) { int32_t b[ROOM / 4] = {0}; int rc = f_cpu(b); *c = b[0]; return rc; }
static int soc_temp(int *c) { int32_t b[ROOM / 4] = {0}; int rc = f_soc(0, b); *c = b[0]; return rc; }
static int fan(unsigned *d) { uint16_t a[ROOM / 2] = {0}; uint64_t b[ROOM / 8] = {0}; int rc = f_fan(a, b); *d = a[0]; return rc; }
static int power(uint32_t w[32]) { uint32_t b[ROOM / 4] = {0}; int rc = f_power(b); memcpy(w, b, 128); return rc; }
static int map(int pid, void *buf, size_t cap, size_t *len) {
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, pid }; *len = cap;
    return sysctl(mib, 4, buf, len, NULL, 0);
}
static int pool(int64_t *size) { *size = (int64_t)f_pool(); return 0; }
static int block(int64_t at, struct fs_block *b) {      // (1: the one at this place, or else the next)
    int64_t a[ROOM / 8] = {0}; int rc = f_block(at, 1, a, 24); b->start = a[0]; b->end = a[1]; return rc;
}
static int thread_name(uint32_t tid, char name[256]) { return f_name(tid, name); }
static int threads(struct fs_thread *out, int cap, int *count) {
    // the list goes to a mapping with a closed page behind it: more than was asked for faults here, and harms nothing
    static struct fs_thread *map; size_t z = (sizeof *out * FS_THREADS + 16383) & ~(size_t)16383;
    if (cap > FS_THREADS) cap = FS_THREADS;
    if (!map) {
        char *m = mmap(NULL, z + 16384, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (m == MAP_FAILED) return -1;
        if (mprotect(m + z, 16384, PROT_NONE)) { munmap(m, z + 16384); return -1; }
        map = (struct fs_thread *)m;
    }
    int32_t n[ROOM / 4] = {0}; n[0] = cap; int rc = f_threads(map, n); *count = n[0];
    if (rc == 0 && n[0] > 0 && n[0] <= cap) memcpy(out, map, sizeof *out * (size_t)n[0]);
    return rc;
}
static int disk(const char *path, uint64_t *total, uint64_t *free_) {
    struct { struct statfs s; char spare[1024]; } b; memset(&b, 0, sizeof b);
    if (statfs(path, &b.s) || strcmp(b.s.f_mntonname, path) || b.s.f_bsize == 0) return -1;   // (not mounted there: its parent's)
    *total = (uint64_t)b.s.f_blocks * b.s.f_bsize;
    *free_ = b.s.f_bavail > 0 ? (uint64_t)b.s.f_bavail * b.s.f_bsize : 0;
    return 0;
}
static int boot(int64_t *t) {
    int mib[2] = { CTL_KERN, KERN_BOOTTIME }; struct timeval tv = {0}; size_t n = sizeof tv;
    if (sysctl(mib, 2, &tv, &n, NULL, 0)) return -1;
    *t = tv.tv_sec; return 0;
}
static int procs(void *buf, size_t cap, size_t *len) {
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0 }; *len = cap;
    return sysctl(mib, 4, buf, len, NULL, 0);
}
static int game(void *buf, size_t cap, int *pid) { size_t len = 0; if (procs(buf, cap, &len)) return -1; *pid = fs_game_pid(buf, len); return 0; }
static double mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static int64_t wall(void) { return time(NULL); }
static void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }

void fs_ps5_ops(struct fs_ops *o) {
    memset(o, 0, sizeof *o);
    if ((f_cpu = fs_ps5_sym("sceKernelGetCpuTemperature"))) o->cpu_temp = cpu_temp;
    if ((f_soc = fs_ps5_sym("sceKernelGetSocSensorTemperature"))) o->soc_temp = soc_temp;
    if ((f_fan = fs_ps5_sym("sceKernelGetCurrentFanDuty"))) o->fan = fan;
    if ((f_power = fs_ps5_sym("sceKernelGetSocPowerConsumption"))) o->power = power;
    if ((f_pool = (uint64_t (*)(void))fs_ps5_sym("sceKernelGetDirectMemorySize"))) o->pool = pool;
    if ((f_block = fs_ps5_sym("sceKernelDirectMemoryQuery"))) o->block = block;
    o->game = game; o->map = map;
    if ((f_threads = fs_ps5_sym("sceKernelGetCpuUsage"))) o->threads = threads;
    if ((f_name = fs_ps5_sym("sceKernelGetThreadName"))) o->thread_name = thread_name;
    o->disk = disk; o->boot = boot; o->procs = procs; o->mono = mono; o->wall = wall; o->sleep_ms = sleep_ms;
    o->root = "/data/fruitbasket"; o->self = getpid();
}
