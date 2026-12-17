// probe.c - run once by hand, with the game closed, on a freshly started console: does each reading of FruitStats work
// here, and how much does each call write? One thread, getters only, ends by itself in a few seconds. Everything goes to
// /data/fruitstats-probe.txt, and each step's name is on the disk before the step runs: if it hangs, the last line says
// where. The only file it writes is that one.
#include "../sensors_ps5.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OUT "/data/fruitstats-probe.txt"
#define PAGE 16384
static int fd; static struct fs_ops O;
static void say(const char *fmt, ...) {
    char b[1024]; va_list a; va_start(a, fmt); int n = vsnprintf(b, sizeof b, fmt, a); va_end(a);
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    if (n > 0) { (void)!write(fd, b, (size_t)n); fsync(fd); }
}
// a page filled with 0xA5 and a closed one behind it: what a call wrote is what changed
static unsigned char *pg[2];
static int pages(void) {
    for (int i = 0; i < 2; i++) {
        pg[i] = mmap(NULL, PAGE * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (pg[i] == MAP_FAILED || mprotect(pg[i] + PAGE, PAGE, PROT_NONE)) return -1;
    }
    return 0;
}
static void fill(void) { memset(pg[0], 0xA5, PAGE); memset(pg[1], 0xA5, PAGE); }
static int wrote(int i) { int n = PAGE; while (n && pg[i][n - 1] == 0xA5) n--; return n; }
static double t0;
#define STEP(name) (say("%s ... ", name), fill(), t0 = O.mono())
#define TOOK ((O.mono() - t0) * 1000)

static unsigned char recs[512 * 1024];
static struct fs_thread ta[FS_THREADS], tb[FS_THREADS];

int main(void) {
    fd = open(OUT, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd < 0) return 1;
    say("FruitStats probe 1, pid %d\nlook-up ... ", getpid());
    fs_ps5_ops(&O);
    say("cpu %d soc %d fan %d power %d vm %d threads %d names %d\n", !!O.cpu_temp, !!O.soc_temp, !!O.fan, !!O.power, !!O.block, !!O.threads, !!O.thread_name);
    if (pages()) { say("no memory\n"); return 1; }

    STEP("boot time"); { int64_t b = 0; int rc = O.boot(&b); say("rc %d, up %lld s, monotonic clock %.0f s\n", rc, (long long)(O.wall() - b), O.mono()); }
    static const char *const at[] = { "/user", "/mnt/ext1", "/mnt/ext0" };
    for (int i = 0; i < 3; i++) {
        STEP(at[i]); uint64_t t = 0, f = 0; int rc = O.disk(at[i], &t, &f);
        say("rc %d, %.1f GB of which %.1f free\n", rc, (double)t / 1e9, (double)f / 1e9);
    }
    STEP("processes"); size_t len = 0; int rc = O.procs(recs, sizeof recs, &len); int32_t size = 0; memcpy(&size, recs, 4);
    say("rc %d, %zu bytes, record %d bytes, %.1f ms\n", rc, len, size, TOOK);
    if (!rc && size >= KP_NEED) for (size_t p = 0; p + (size_t)size <= len; p += (size_t)size) {
        int32_t pid; int64_t st, rss; memcpy(&pid, recs + p + KP_PID, 4); memcpy(&st, recs + p + KP_START, 8); memcpy(&rss, recs + p + KP_RSS, 8);
        say("  %5d %-20.20s start %lld pages %lld\n", pid, (char *)recs + p + KP_COMM, (long long)st, (long long)rss);
    }
    say("owner files ... "); static struct fs_app apps[FS_APPS]; int na = fs_apps_read(O.root, apps, FS_APPS), host = fs_host_pid(O.root);
    say("%d apps, phoned is pid %d\n", na, host);
    for (int i = 0; i < na; i++) say("  %-20s owner %lld\n", apps[i].slug, (long long)apps[i].owner);
    if (!rc) {
        static struct fs_list l; fs_list_make(&l, recs, len, apps, na, host, getpid(), O.wall());
        say("list: %d rows of %d\n", l.n, l.total);
        for (int i = 0; i < l.n; i++) say("  kind %d pid %d '%s' %d MB, %lld s\n", l.row[i].kind, l.row[i].pid, l.row[i].name, l.row[i].mem_mb, (long long)l.row[i].run_s);
    }

    int (*cpu)(void *) = (int (*)(void *))fs_ps5_sym("sceKernelGetCpuTemperature");
    int (*soc)(int, void *) = (int (*)(int, void *))fs_ps5_sym("sceKernelGetSocSensorTemperature");
    int (*fan)(void *, void *) = (int (*)(void *, void *))fs_ps5_sym("sceKernelGetCurrentFanDuty");
    int (*vm)(int, int, void *, void *) = (int (*)(int, int, void *, void *))fs_ps5_sym("get_page_table_stats");
    int (*power)(void *) = (int (*)(void *))fs_ps5_sym("sceKernelGetSocPowerConsumption");
    int32_t a, b;
    if (cpu) { STEP("CPU temperature"); rc = cpu(pg[0]); memcpy(&a, pg[0], 4); say("rc %#x, %d C, wrote %d, %.2f ms\n", rc, a, wrote(0), TOOK); }
    if (soc) { STEP("SoC temperature"); rc = soc(0, pg[0]); memcpy(&a, pg[0], 4); say("rc %#x, %d C, wrote %d, %.2f ms\n", rc, a, wrote(0), TOOK); }
    if (fan) { STEP("fan"); rc = fan(pg[0], pg[1]); uint16_t d; memcpy(&d, pg[0], 2); say("rc %#x, duty %u of 1024, wrote %d and %d, %.2f ms\n", rc, d, wrote(0), wrote(1), TOOK); }
    if (vm) for (int v = 0; v < 2; v++) {
        STEP(v ? "memory, game" : "memory, system"); rc = vm(v, 1, pg[0], pg[1]); memcpy(&a, pg[0], 4); memcpy(&b, pg[1], 4);
        say("rc %#x, total %d MB, free %d MB, wrote %d and %d, %.2f ms\n", rc, a, b, wrote(0), wrote(1), TOOK);
    }
    if (power) {
        STEP("power"); rc = power(pg[0]); double ms = TOOK; uint32_t w[32]; memcpy(w, pg[0], sizeof w);
        say("rc %#x, wrote %d, %.2f ms\n", rc, wrote(0), ms);
        for (int r = 0; r < 8; r++) say("  rail %d: %u mW %u mV %u mA\n", r, w[r * 3], w[r * 3 + 1], w[r * 3 + 2]);
    }
    if (O.threads && O.thread_name) {
        int n = 0, m = 0; STEP("threads"); rc = O.threads(ta, FS_THREADS, &n); double s0 = t0;
        say("rc %#x, %d threads, %.2f ms\n", rc, n, TOOK);
        if (!rc && n > 0 && n <= FS_THREADS) {
            STEP("thread names"); int bad = 0, k = 0, at_[32]; char nm[32][24];
            for (int i = 0; i < n; i++) {
                char s[256] = {0}; if (O.thread_name(ta[i].tid, s)) { bad++; continue; }
                if (!strncmp(s, "SceIdleCpu", 10) && k < 32) { at_[k] = i; snprintf(nm[k++], 24, "%.23s", s); }
            }
            say("%d idle threads, %d without a name, %.1f ms\n", k, bad, TOOK);
            say("waiting 2 s ... "); O.sleep_ms(2000);
            STEP("threads again"); rc = O.threads(tb, FS_THREADS, &m); double dt = t0 - s0; say("rc %#x, %d threads\n", rc, m);
            for (int j = 0; !rc && j < k; j++) for (int i = 0; i < m && i < FS_THREADS; i++) if (tb[i].tid == ta[at_[j]].tid) {
                double r = (double)(tb[i].user_s - ta[at_[j]].user_s + tb[i].sys_s - ta[at_[j]].sys_s) +
                           (double)(tb[i].user_us - ta[at_[j]].user_us + tb[i].sys_us - ta[at_[j]].sys_us) / 1e6;
                say("  %-14s idle %.1f %%\n", nm[j], r * 100 / dt); break;
            }
        }
    }
    say("done\n"); close(fd); return 0;
}
