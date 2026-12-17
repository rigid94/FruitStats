#pragma once
#include <stdio.h>
#include "../sensors.h"
static int fails __attribute__((unused)), checks __attribute__((unused));
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define REPORT(name) (printf("%s: %d checks, %d failed\n", name, checks, fails), fails != 0)

// fake_ps5.c: a console whose readings the test sets. The clock only moves when the test moves it.
struct fake {
    double t; int64_t wall, boot;
    int cpu, soc, rc_cpu, rc_soc, rc_fan, rc_power, rc_threads, rc_procs; unsigned duty;
    uint32_t mw[8]; int game; int64_t pool; struct fs_block blk[8]; int nblk; unsigned char map[8 * 144]; int nmap, rc_map;
    int lanes, nthreads, names_fail; double busy[FS_LANES]; uint32_t tid0;   // how busy each logical CPU is, 0..1
    double idle[FS_LANES];                              // run time of each idle thread so far
    unsigned char *recs; size_t rlen;
    int calls_fast, calls_power, calls_threads, calls_names, calls_procs, calls_disk, calls_map;
    volatile int hang;                                  // cpu_temp does not come back while set
};
extern struct fake F;
void fake_reset(struct fs_ops *o, const char *root);
void fake_map(int type, int64_t off_mb, int64_t mb, int pages);   // one more record in the game's memory map
void fake_run(double s);                                // moves the clock in 0.2 s rounds, an fs_step() in each
size_t rec(unsigned char *b, int size, int pid, const char *comm, int64_t start, int64_t pages);
