// gamemem.c - run once by hand, WITH THE GAME OPEN: what does the kernel say the game has in memory? Reads only, through
// the same sysctl phoned uses at each game start (KERN_PROC_VMMAP), and libkernel's getters for direct memory. It never opens, stops or writes to
// the game. Out: /data/fruitstats-gamemem.txt (each step named before it runs) and the map as the kernel gave it,
// /data/fruitstats-gamemem-1.bin, for adding up on the PC. (Run 1 read the map twice, 10 s apart: no difference.)
#include "../sensors_ps5.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <unistd.h>

#define OUT "/data/fruitstats-gamemem"
#define MAP_BUF (16 << 20)
static int fd; static struct fs_ops O;
static void say(const char *fmt, ...) {
    char b[512]; va_list a; va_start(a, fmt); int n = vsnprintf(b, sizeof b, fmt, a); va_end(a);
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    if (n > 0) { (void)!write(fd, b, (size_t)n); fsync(fd); }
}
static unsigned char recs[512 * 1024];
static int game(int64_t *pages) {                       // the one eboot.bin, 0: none (or more than one)
    size_t len = 0; int found = 0, n = 0; if (O.procs(recs, sizeof recs, &len)) return 0;
    for (size_t at = 0; at + KP_NEED <= len;) {
        int32_t size, pid; memcpy(&size, recs + at, 4); if (size < KP_NEED || (size_t)size > len - at) break;
        memcpy(&pid, recs + at + KP_PID, 4);
        if (!strncmp((char *)recs + at + KP_COMM, "eboot.bin", 20)) { found = pid; n++; memcpy(pages, recs + at + KP_RSS, 8); }
        at += (size_t)size;
    }
    return n == 1 ? found : 0;
}
static void map(int pid, int k, unsigned char *buf) {
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, pid }; size_t len = MAP_BUF; double t = O.mono();
    say("map %d ... ", k); int rc = sysctl(mib, 4, buf, &len, NULL, 0), e = errno; double ms = (O.mono() - t) * 1000;
    if (rc) { say("failed, errno %d, %.1f ms\n", e, ms); return; }
    int n = 0; int32_t size = 0, first = 0; size_t at = 0;
    for (; at + 4 <= len; at += (size_t)size) { memcpy(&size, buf + at, 4); if (size < 64 || (size_t)size > len - at) break; if (!n++) first = size; }
    say("%zu bytes, %d records (first %d bytes), %zu left over, %.1f ms\n", len, n, first, len - at, ms);
    char p[64]; snprintf(p, sizeof p, OUT "-%d.bin", k); int f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (f < 0) { say("can't save it, errno %d\n", errno); return; }
    for (size_t o = 0; o < len;) { ssize_t w = write(f, buf + o, len - o); if (w <= 0) { say("save cut at %zu\n", o); break; } o += (size_t)w; }
    close(f);
}
static void kernel(void) {                              // the two figures FruitStats 0.2 has, for the same moment
    int all = 0, left = 0, rc; int64_t pages = -1; int pid = game(&pages);
    say("process %d: %lld pages, %lld MB\n", pid, (long long)pages, (long long)(pages * KP_PAGE_KB / 1024));
    int (*vm)(int, int, void *, void *) = (int (*)(int, int, void *, void *))fs_ps5_sym("get_page_table_stats");
    if (vm) { int32_t t[16] = {0}, f[16] = {0}; rc = vm(1, 1, t, f); all = t[0]; left = f[0]; say("page table stats, game: rc %#x, %d and %d\n", rc, all, left); }
}
// Run 2: the map leaves 6.3 GB of direct memory unaccounted for. Is it free, or the game's without being in its map? These
// are the plain getters of libkernel, on this process's own view of direct memory: whether that is the game's pool too is
// the first thing to see (are the blocks of the game's map in it?).
struct block { int64_t start, end; int32_t type, pad; };
static void direct(void) {
    uint64_t (*size)(void) = (uint64_t (*)(void))fs_ps5_sym("sceKernelGetDirectMemorySize");
    int (*avail)(int64_t, int64_t, size_t, int64_t *, size_t *) = (int (*)(int64_t, int64_t, size_t, int64_t *, size_t *))fs_ps5_sym("sceKernelAvailableDirectMemorySize");
    int (*query)(int64_t, int, void *, size_t) = (int (*)(int64_t, int, void *, size_t))fs_ps5_sym("sceKernelDirectMemoryQuery");
    int (*stats)(int, int, void *, void *) = (int (*)(int, int, void *, void *))fs_ps5_sym("get_page_table_stats");
    for (int vm = 0; stats && vm < 2; vm++) for (int ty = 1; ty < 3; ty++) {
        int32_t t[16] = {0}, f[16] = {0}; say("entries, vm %d type %d ... ", vm, ty); int rc = stats(vm, ty, t, f); say("rc %#x, %d of %d used\n", rc, t[0] - f[0], t[0]);
    }
    uint64_t all = 0; if (size) { say("direct memory size ... "); all = size(); say("%llu MB\n", (unsigned long long)(all >> 20)); }
    if (avail && all && all <= 64ULL << 30) {
        int64_t at[8] = {0}; size_t z[8] = {0}; say("largest free ... "); int rc = avail(0, (int64_t)all, 16384, at, z);
        say("rc %#x, %llu MB at %#llx\n", rc, (unsigned long long)(z[0] >> 20), (unsigned long long)at[0]);
    }
    if (!query) return;
    int64_t at = 0, used = 0; int n = 0, rc = 0; say("blocks ...\n");
    for (; n < 4000; n++) {                             // (1: the block at this place, or else the next one)
        struct block b[8]; memset(b, 0, sizeof b); rc = query(at, 1, b, sizeof b[0]);
        if (rc || b[0].end <= at || b[0].start > b[0].end) break;
        used += b[0].end - b[0].start; at = b[0].end;
        if (n < 400) say("  %#llx..%#llx %llu MB type %d\n", (unsigned long long)b[0].start, (unsigned long long)b[0].end, (unsigned long long)((b[0].end - b[0].start) >> 20), b[0].type);
    }
    say("%d blocks, %llu MB, stopped at %#llx with rc %#x\n", n, (unsigned long long)(used >> 20), (unsigned long long)at, rc);
}
int main(void) {
    fd = open(OUT ".txt", O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd < 0) return 1;
    say("FruitStats game memory probe 2, pid %d\n", getpid()); fs_ps5_ops(&O);
    int64_t pages = 0; int pid = game(&pages); if (!pid) { say("no game running (or not just one)\n"); return 0; }
    unsigned char *buf = mmap(NULL, MAP_BUF, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); if (buf == MAP_FAILED) { say("no memory\n"); return 1; }
    kernel(); map(pid, 1, buf); direct(); say("done\n"); close(fd); return 0;
}
