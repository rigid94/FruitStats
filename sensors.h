// sensors.h - FruitStats' readings: one worker thread takes them, the phone's loop copies the latest with fs_get().
// Read-only. sensors.c never calls the console itself: everything goes through struct fs_ops, which sensors_ps5.c fills
// on the PS5 and tests/fake_ps5.c on the PC.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "procs.h"
#include "gamemem.h"

#define FS_NONE (-1)            // a value that could not be read: the screen shows "--"
#define FS_LANES 16             // logical CPUs
#define FS_THREADS 3072         // the thread list's room, in entries (about 1400 threads run on a 13.60 console)
#define FS_HISTORY 360          // history slots...
#define FS_SLOT_S 10            // ...of this many seconds: one hour
#define FS_STALL_S 5.0          // a call that takes longer than this: "Readings stopped"
#define FS_DISKS 3              // /user, M.2 (/mnt/ext1), USB (/mnt/ext0)

struct fs_thread {              // sceKernelGetCpuUsage's entry
    int32_t state; uint32_t tid;
    int64_t user_s, user_us, sys_s, sys_us;
};
_Static_assert(sizeof(struct fs_thread) == 40, "the kernel writes 40 bytes an entry");

// Every call returns 0 when it worked. A NULL one is missing on this firmware.
struct fs_ops {
    int (*cpu_temp)(int *c);
    int (*soc_temp)(int *c);
    int (*fan)(unsigned *duty);                         // 0..1024
    int (*power)(uint32_t w[32]);                       // 8 rails of mW, mV, mA; the kernel writes 112 of the 128 bytes
    int (*game)(void *buf, size_t cap, int *pid);       // the game's pid, 0: none (buf: scratch)
    int (*map)(int pid, void *buf, size_t cap, size_t *len);   // KERN_PROC_VMMAP's records
    int (*pool)(int64_t *size);                         // a game's direct memory, bytes
    int (*block)(int64_t at, struct fs_block *b);       // the taken block at or after a place; not 0: none left
    int (*threads)(struct fs_thread *out, int cap, int *count);
    int (*thread_name)(uint32_t tid, char name[256]);
    int (*disk)(const char *path, uint64_t *total, uint64_t *free_);
    int (*boot)(int64_t *unix_s);
    int (*procs)(void *buf, size_t cap, size_t *len);   // KERN_PROC_PROC's records
    double (*mono)(void);                               // seconds, never goes back
    int64_t (*wall)(void);                              // unix seconds
    void (*sleep_ms)(int ms);
    const char *root;                                   // "/data/fruitbasket" (a folder of the test's on the PC)
    int self;                                           // our own pid
};

enum { FS_HIDDEN, FS_SHOWN, FS_LISTING };               // off the phone, on it, on it with the Running tab open

struct fs_view {                                        // everything the screens show
    double at;                                          // mono() of the last temperature reading, 0: none yet
    int stalled;                                        // a call has not come back for FS_STALL_S
    int cpu_c, soc_c, fan_pct, load_pct;                // FS_NONE: not read
    int gpu_mw, cpu_mw;                                 // rails 0 and 1. No total: rail 2 sits at 85 W with the console idle
    int mem_game_mb; struct fs_game_mem mem;            // what the game holds, 0 without one; and what that is made of
    int64_t uptime_s;
    struct { uint64_t total, free_; } disk[FS_DISKS];   // total 0: not there
    char host_version[16];                              // FruitBasket's, "" unknown (read with the disks)
    struct fs_list list;                                // the Running tab
    double list_at;
};
struct fs_point { int16_t cpu, soc, fan; };             // FS_NONE: a gap

void fs_init(const struct fs_ops *ops);                 // forgets everything; starts nothing
int  fs_start(void);                                    // the worker thread; 0: running
void fs_stop(void);                                     // asks it to end (never waits: it may be stuck in a call)
void fs_watch(int mode);                                // FS_HIDDEN / FS_SHOWN / FS_LISTING
void fs_get(struct fs_view *v);
int  fs_history(struct fs_point *out, int n);           // the newest n slots, oldest first; returns n
void fs_alert_set(int on, int limit_c);
int  fs_alert_take(void);                               // the temperature that set the alert off, once; 0: none
void fs_step(void);                                     // one round of whatever is due (the worker's; the tests call it)
