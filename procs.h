// procs.h - the running payloads, from the kernel's process records (KERN_PROC_PROC) and FruitBasket's own files. Plain
// buffers in, rows out: no console calls, so the PC tests run all of it.
#pragma once
#include <stddef.h>
#include <stdint.h>

// struct kinfo_proc as the SDK's headers place it (sensors_ps5.c checks these at build time). Records are stepped by the
// size the kernel gives in the first field: 1096 bytes on 13.60, where the header says 1088.
#define KP_PID 72
#define KP_RSS 264              // resident pages
#define KP_START 336            // seconds, microseconds (int64 each)
#define KP_COMM 447             // 20 bytes
#define KP_NEED 467
#define KP_PAGE_KB 16

#define FS_APPS 32
#define FS_ROWS 64
#define FS_LAUNCHES 96

struct fs_app {
    char slug[24], name[48], version[16];
    int64_t owner; int32_t owner_ns;                    // when its owner file was written; ns 0: only the second is known
    uint32_t token; int has_token;                      // what the file holds (client.c's g_token)
};

enum { FS_APP, FS_GAME, FS_PAYLOAD };                   // in the order the list shows them (payloads without a name last)
struct fs_row {
    int kind, pid, self; char name[48];                 // name "" : an unnamed payload (the screen says its pid)
    int mem_mb; int64_t run_s;                          // FS run time, -1: unknown
};
struct fs_list { int n, total; struct fs_row row[FS_ROWS]; };   // total: how many there are, rows or not

int fs_apps_read(const char *root, struct fs_app *out, int max);   // <root>/phoned/apps and each app's owner file
// What phoned launched since it started, oldest first, from its log (phoned.log.1, then phoned.log)
struct fs_launch { char slug[24]; int tod; };           // tod: the log's time of day, seconds
int fs_launches_read(const char *root, struct fs_launch *out, int max);
// Tells apart the payloads phoned launched in one go, and remembers them by pid and start: fs_list_make then names them.
// Returns how many it remembers.
int fs_learn(const void *buf, size_t len, const struct fs_app *apps, int napps, const struct fs_launch *la, int nla, int self_pid);
void fs_forget(void);
int fs_game_pid(const void *buf, size_t len);                        // 0: no game, -1: can't tell (more than one)
int fs_host_pid(const char *root);                                 // phoned's pid, from <root>/phoned/owner; 0: unknown
void fs_list_make(struct fs_list *l, const void *buf, size_t len, const struct fs_app *apps, int napps,
                  int host_pid, int self_pid, int64_t now);
