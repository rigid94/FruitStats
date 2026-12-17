#include "testkit.h"
#include <stdlib.h>
#include <unistd.h>
static struct fs_ops O; static struct fs_view V; static struct fs_point H[FS_HISTORY];
static void begin(int mode) { fake_reset(&O, "/nonexistent"); fs_init(&O); fs_watch(mode); }
#define GET() fs_get(&V)

static void values(void) {
    begin(FS_HIDDEN); GET(); CHECK(V.at == 0 && V.cpu_c == FS_NONE && V.fan_pct == FS_NONE, "before the first reading");
    fs_watch(FS_SHOWN); fake_run(1); GET();
    CHECK(V.cpu_c == 50 && V.soc_c == 48 && V.fan_pct == 50, "%d %d %d", V.cpu_c, V.soc_c, V.fan_pct);
    CHECK(V.gpu_mw == 90000 && V.cpu_mw == 20000, "%d %d", V.gpu_mw, V.cpu_mw);
    CHECK(V.mem_game_mb == 10240 && V.mem.direct_mb == 10000 && V.mem.mapped_mb == 5000 && V.mem.rest_mb == 240, "%d %d %d", V.mem_game_mb, V.mem.mapped_mb, V.mem.rest_mb);
    CHECK(V.uptime_s == 3600 && V.disk[0].total == 800 && V.disk[0].free_ == 300 && V.disk[1].total == 0, "disks");
    F.game = 0; fake_run(30.2); GET(); CHECK(V.mem_game_mb == 0, "no game: %d", V.mem_game_mb);
    F.game = -1; fake_run(30.2); GET(); CHECK(V.mem_game_mb == FS_NONE, "two games"); F.game = 40; fake_run(30.2); GET(); CHECK(V.mem_game_mb == 10240, "back");
    F.blk[1].end = 4500LL << 20; fake_run(30.2); GET(); CHECK(V.mem_game_mb == FS_NONE, "mapped but not taken: not the game's pool");
    F.blk[1].end = 10000LL << 20; F.rc_map = -1; fake_run(30.2); GET(); CHECK(V.mem_game_mb == FS_NONE, "no map"); F.rc_map = 0;
    F.wall = F.boot - 5; fake_run(31); GET(); CHECK(V.uptime_s == FS_NONE, "a clock set back: %lld", (long long)V.uptime_s);
}
static void bad_values(void) {
    begin(FS_SHOWN); fake_run(1);
    F.rc_cpu = (int)0x80020002; F.soc = 26747; F.duty = 65535; F.mw[1] = 4000000; fake_run(1.2); GET();
    CHECK(V.cpu_c == FS_NONE && V.soc_c == FS_NONE && V.fan_pct == FS_NONE && V.cpu_mw == FS_NONE && V.gpu_mw == 90000, "absurd values are shown as none");
    F.rc_cpu = 0; F.cpu = 0; fake_run(1.2); GET(); CHECK(V.cpu_c == FS_NONE, "0 is no temperature");
    F.cpu = 61; fake_run(1.2); GET(); CHECK(V.cpu_c == 61, "it comes back");
    // a firmware without any of them
    begin(FS_SHOWN); O.cpu_temp = NULL; O.soc_temp = NULL; O.fan = NULL; O.power = NULL; O.game = NULL; O.map = NULL; O.pool = NULL; O.block = NULL; O.threads = NULL; O.thread_name = NULL; O.procs = NULL;
    fs_init(&O); fs_watch(FS_LISTING); fake_run(5); GET();
    CHECK(V.cpu_c == FS_NONE && V.load_pct == FS_NONE && V.mem_game_mb == FS_NONE && V.disk[0].total == 800, "only the missing ones are missing");
}
static void load(void) {
    begin(FS_SHOWN); for (int l = 0; l < 16; l++) F.busy[l] = l < 8 ? 0.75 : 0.25;
    fake_run(1); GET(); CHECK(V.load_pct == FS_NONE, "one sample is no load: %d", V.load_pct);
    fake_run(4); GET(); CHECK(abs(V.load_pct - 50) <= 1, "%d", V.load_pct);
    int names = F.calls_names; fake_run(10); CHECK(F.calls_names == names, "names are looked up once");
    for (int l = 0; l < 16; l++) F.busy[l] = 1;
    fake_run(4.4); GET(); CHECK(V.load_pct == 100, "%d", V.load_pct);
    F.tid0 += 5000; fake_run(2.2); GET(); CHECK(V.load_pct == FS_NONE, "the idle threads went away: %d", V.load_pct);
    fake_run(4.4); GET(); CHECK(V.load_pct == 100, "and were found again: %d", V.load_pct);
    F.rc_threads = -1; fake_run(2.2); GET(); CHECK(V.load_pct == FS_NONE, "refused"); F.rc_threads = 0;
    F.nthreads = FS_THREADS + 1; fake_run(2.2); GET(); CHECK(V.load_pct == FS_NONE, "more threads than room");
    begin(FS_SHOWN); F.lanes = 8; F.busy[0] = 0.8; fake_run(5); GET(); CHECK(V.load_pct == 10, "8 lanes: %d", V.load_pct);
    begin(FS_SHOWN); F.names_fail = 1; fake_run(60); GET(); CHECK(V.load_pct == FS_NONE && F.calls_names <= 65 * 4, "it gives up: %d name calls", F.calls_names);
    // hidden for a while: the first figure after coming back is of now, not of the whole pause
    begin(FS_SHOWN); fake_run(5); fs_watch(FS_HIDDEN); fake_run(8); for (int l = 0; l < 16; l++) F.busy[l] = 0.5;
    fs_watch(FS_SHOWN); fake_run(2.6); GET(); CHECK(abs(V.load_pct - 50) <= 1, "%d", V.load_pct);
}
static void pace(void) {
    begin(FS_SHOWN); fake_run(59); CHECK(abs(F.calls_fast - 60) <= 12, "%d a minute", F.calls_fast);
    CHECK(F.calls_procs == 0, "no process list off its tab"); CHECK(F.calls_map == 2, "%d", F.calls_map); CHECK(F.calls_disk <= 3 * 3, "%d", F.calls_disk); fake_run(60); CHECK(F.calls_procs == 1, "but for one look a minute after the start: %d", F.calls_procs); F.calls_procs = 0;
    fs_watch(FS_LISTING); fake_run(12); CHECK(F.calls_procs >= 3 && F.calls_procs <= 5, "%d", F.calls_procs);
    fs_watch(FS_HIDDEN); fake_run(2); int f = F.calls_fast, p = F.calls_power, t = F.calls_threads, d = F.calls_disk, l = F.calls_procs, g = F.calls_map;
    fake_run(120); CHECK(F.calls_fast - f >= 11 && F.calls_fast - f <= 13, "%d in 2 minutes hidden", F.calls_fast - f);
    CHECK(p == F.calls_power && t == F.calls_threads && d == F.calls_disk && l == F.calls_procs && g == F.calls_map, "hidden: temperatures and fan only");
    f = F.calls_fast; fs_watch(FS_SHOWN); fake_run(0.2); CHECK(F.calls_fast == f + 1, "coming on screen reads at once");
}
static void history(void) {
    begin(FS_HIDDEN); CHECK(fs_history(H, 5) == 5 && H[4].cpu == FS_NONE, "empty");
    fake_run(100); F.cpu = 70; fake_run(20); fs_history(H, FS_HISTORY);
    CHECK(H[359].cpu == 70 && H[359].soc == 48 && H[359].fan == 50, "%d %d %d", H[359].cpu, H[359].soc, H[359].fan);
    CHECK(H[352].cpu == 50 && H[340].cpu == FS_NONE, "%d %d", H[352].cpu, H[340].cpu);
    F.t += 60; fake_run(10); fs_history(H, 20); int gap = 0, from = 0;
    for (int i = 12; i < 19; i++) { if (H[i].cpu == FS_NONE) gap++; else from = 1; }
    CHECK(gap >= 5 && from, "a minute's gap stays a gap: %d", gap);
    for (int i = 0; i < 400; i++) { F.cpu = 40 + i % 50; fake_run(10); }      // past the hour: it wraps
    fs_history(H, FS_HISTORY); int holes = 0; for (int i = 0; i < FS_HISTORY; i++) holes += H[i].cpu == FS_NONE;
    CHECK(holes <= 12, "%d holes after wrapping", holes);
    F.t -= 500; fake_run(2); struct fs_point last = H[359]; fs_history(H, 1); CHECK(H[0].cpu == last.cpu, "a clock going back keeps what there is");
    F.t += 10000; fake_run(10.4); fs_history(H, FS_HISTORY); holes = 0; for (int i = 0; i < FS_HISTORY; i++) holes += H[i].cpu == FS_NONE;
    CHECK(holes >= 358, "over an hour off: %d", holes);
}
static void readings(int n) { for (int to = F.calls_fast + n; F.calls_fast < to;) fake_run(0.2); }
static void alert(void) {
    begin(FS_HIDDEN); F.cpu = 99; fake_run(60); CHECK(fs_alert_take() == 0, "off by default");
    fs_alert_set(1, 85); F.cpu = 84; fake_run(60); CHECK(fs_alert_take() == 0, "under the limit");
    F.cpu = 90; readings(2); F.cpu = 80; readings(1); F.cpu = 90; readings(2); CHECK(fs_alert_take() == 0, "never three in a row");
    readings(1); CHECK(fs_alert_take() == 90, "three in a row"); CHECK(fs_alert_take() == 0, "once");
    fake_run(500); CHECK(fs_alert_take() == 0, "not again within 10 minutes"); fake_run(120); CHECK(fs_alert_take() == 90, "still hot after 10");
    F.cpu = 50; F.soc = 88; fake_run(700); CHECK(fs_alert_take() == 88, "the SoC counts too");
    F.soc = 48; F.rc_cpu = -1; F.cpu = 120; fake_run(700); CHECK(fs_alert_take() == 0, "a failed reading never sets it off");
}
static void hang(void) {                                // a call that never comes back, on the real thread
    begin(FS_SHOWN); GET(); CHECK(fs_start() == 0, "thread"); for (int i = 0; i < 500 && !V.at; i++) { usleep(2000); GET(); }
    CHECK(V.cpu_c == 50, "%d", V.cpu_c); F.hang = 1; F.t += 2; usleep(50000); GET(); CHECK(!V.stalled, "2 s is not yet a stall... ");
    F.t += 2; GET(); CHECK(!V.stalled, "nor 2 more"); F.t += 4; GET(); CHECK(V.stalled && V.cpu_c == 50, "stalled, and fs_get still answers");
    int n = F.calls_fast; F.t += 60; usleep(50000); CHECK(F.calls_fast == n, "nothing tries again");
    fs_stop(); F.hang = 0; usleep(50000); GET(); CHECK(!V.stalled, "it came back");
}
int main(void) { values(); bad_values(); load(); pace(); history(); alert(); hang(); return REPORT("sensors"); }
