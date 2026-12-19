// app.c - FruitStats' screens (layout.py lists what each page's texts and ints carry). The readings come from sensors.c's
// worker thread; this file only formats the latest ones, so a reading that hangs never holds up the phone.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "phone.h"
#include "app_gen.h"
#include "sensors.h"
#include "chart.h"
#ifndef FRUITSTATS_TEST
#include <sys/resource.h>
#include <ps5/kernel.h>
#include "sensors_ps5.h"
static void ops_make(struct fs_ops *o) { fs_ps5_ops(o); }
static int worker_start(void) { return fs_start(); }
static uint32_t firmware(void) { return kernel_get_fw_version(); }
static double cpu_used(void) {
    struct rusage u; if (getrusage(RUSAGE_SELF, &u)) return 0;
    return (double)(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double)(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
}
#endif

enum { PG_NOW, PG_HISTORY, PG_RUNNING, PG_SYSTEM };
#define LIMIT_LOW 70
#define LIMIT_HIGH 95
#define DASH "--"

static int g_page, g_f, g_alert, g_limit, g_hour;       // the page; the options: Fahrenheit, alert on, its limit, the hour
static int g_hot;                                       // an alert that still has to go out: its temperature
static uint32_t g_fw;
static double g_drawn, g_chart_at, g_log_at;
static int g_logged_game;
static struct fs_view V;

// ---- words ----
static const char *unit(void) { return g_f ? "°F" : "°C"; }
static int deg(int c) { return g_f ? (int)lround(c * 9.0 / 5.0 + 32) : c; }
static const char *temp(char *b, size_t n, int c) { if (c == FS_NONE) return DASH; snprintf(b, n, "%d%s", deg(c), unit()); return b; }
static const char *percent(char *b, size_t n, int p) { if (p == FS_NONE) return DASH; snprintf(b, n, "%d%%", p); return b; }
static const char *watts(char *b, size_t n, int mw) {
    if (mw == FS_NONE) return DASH;
    if (mw < 9950) snprintf(b, n, "%.1f W", mw / 1000.0); else snprintf(b, n, "%d W", (mw + 500) / 1000);
    return b;
}
// "Reserved": a game takes its memory once and shares it out itself. How much of it is in use, only the game knows.
static const char *memory(char *b, size_t n, int used) { if (used == FS_NONE) return DASH; snprintf(b, n, "%.1f GB reserved", used / 1024.0); return b; }
static const char *span(char *b, size_t n, int64_t s) {
    if (s < 0) return DASH;
    if (s < 60) snprintf(b, n, "%d s", (int)s);
    else if (s < 3600) snprintf(b, n, "%d min", (int)(s / 60));
    else if (s < 86400) snprintf(b, n, "%d h %d min", (int)(s / 3600), (int)(s / 60 % 60));
    else snprintf(b, n, "%lld d %d h", (long long)(s / 86400), (int)(s / 3600 % 24));
    return b;
}
static const char *space(char *b, size_t n, int i) {
    if (!V.disk[i].total) return i && V.disk[0].total ? "None" : DASH;   // (the PS5's own is always there once they are read)
    snprintf(b, n, "%.0f of %.0f GB", (double)V.disk[i].free_ / 1e9, (double)V.disk[i].total / 1e9); return b;
}

// ---- pages ----
static void show_now(void) {
    char b[48]; int game = V.mem_game_mb;
    phone_int(0, V.fan_pct < 0 ? 0 : V.fan_pct); phone_int(1, 100); phone_int(4, V.load_pct < 0 ? 0 : V.load_pct);
    phone_text(0, temp(b, sizeof b, V.cpu_c)); phone_text(1, temp(b, sizeof b, V.soc_c));
    phone_text(2, percent(b, sizeof b, V.fan_pct)); phone_text(4, percent(b, sizeof b, V.load_pct));
    phone_text(6, game == 0 ? "No game" : memory(b, sizeof b, game));
    phone_text(7, watts(b, sizeof b, V.gpu_mw)); phone_text(8, watts(b, sizeof b, V.cpu_mw));
    phone_text(9, V.stalled ? "Readings stopped. These are the last ones." : V.at > 0 ? "Updated every second." : "Reading...");
}
static void range(int text_, const struct fs_point *h, int n, int what) {
    int lo = 1000, hi = -1; char b[48];
    for (int i = 0; i < n; i++) {
        int v = what == 0 ? h[i].cpu : what == 1 ? h[i].soc : h[i].fan;
        if (v == FS_NONE) continue;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (hi < 0) snprintf(b, sizeof b, DASH);
    else if (what == 2) snprintf(b, sizeof b, "%d to %d%%", lo, hi);
    else snprintf(b, sizeof b, "%d to %d%s", deg(lo), deg(hi), unit());
    phone_text(text_, b);
}
static void show_history(double now, int fresh) {
    static struct fs_point h[FS_HISTORY]; static uint8_t px[CH_H][CH_W][4], bc[CH_SIDE * CH_SIDE]; char b[48];
    int n = fs_history(h, g_hour ? FS_HISTORY : 600 / FS_SLOT_S);
    phone_int(2, g_hour);
    phone_text(0, temp(b, sizeof b, V.cpu_c)); range(1, h, n, 0); phone_text(2, temp(b, sizeof b, V.soc_c)); range(4, h, n, 1);
    phone_text(5, percent(b, sizeof b, V.fan_pct)); range(6, h, n, 2);
    phone_text(7, temp(b, sizeof b, CH_HIGH)); phone_text(8, temp(b, sizeof b, (CH_HIGH + CH_LOW) / 2)); phone_text(9, temp(b, sizeof b, CH_LOW));
    if (!fresh && now >= g_chart_at && now - g_chart_at < 5) return;
    g_chart_at = now; chart_draw(h, n, px);
    for (int i = 0; i < 2; i++) { chart_pack(px, i, bc); phone_picture(i ? PIC_CHART1 : PIC_CHART0, bc, sizeof bc); }
}
// The Running page's rows. Never none: the first row always shows (layout.py: first_row_stays), it is what the selector
// lands on when the page opens.
static int g_list_arm;                                   // the page just opened: the selector to row 0 (again when the list lands)
static void list_waiting(void) { phone_list_row(0, 0, 0, "Reading the list...", " "); phone_list_count(0, 1); }
static void show_running(void) {
    if (V.list_at <= 0) { list_waiting(); if (g_list_arm) phone_list_focus(0, 0); return; }
    int n = V.list.n < PHONE_ROWS_MAX ? V.list.n : PHONE_ROWS_MAX, more = V.list.total > n ? V.list.total - n + 1 : 0;   // (+ 1: the last row says it)
    for (int i = 0; i < n; i++) {
        const struct fs_row *r = &V.list.row[i]; char t[96], s[128], m[24], u[32];
        if (more && i == n - 1) { snprintf(t, sizeof t, "And %d more", more); phone_list_row(0, i, 0, t, "This list has room for 32."); break; }
        if (r->name[0]) snprintf(t, sizeof t, "%s", r->name); else snprintf(t, sizeof t, "Unnamed payload, pid %d", r->pid);
        if (r->mem_mb < 0) snprintf(m, sizeof m, DASH);
        else if (r->mem_mb < 1024) snprintf(m, sizeof m, "%d MB", r->mem_mb);
        else snprintf(m, sizeof m, "%.1f GB", r->mem_mb / 1024.0);
        snprintf(s, sizeof s, "%s, %s, for %s", r->self ? "This app" : r->kind == FS_APP ? "FruitBasket app" : r->kind == FS_GAME ? "Game" : "Payload", m, span(u, sizeof u, r->run_s));
        phone_list_row(0, i, 0, t, s);
    }
    if (!n) { phone_list_row(0, 0, 0, "Nothing running", " "); n = 1; }
    phone_list_count(0, n);
    if (g_list_arm) { phone_list_focus(0, 0); g_list_arm = 0; }   // (once: later updates leave the selector where it is)
}
static void show_system(void) {
    char b[48];
    for (int i = 0; i < 3; i++) phone_text(i, space(b, sizeof b, i));
    phone_text(4, span(b, sizeof b, V.uptime_s));
    if (g_fw) snprintf(b, sizeof b, "%x.%02x", g_fw >> 24, g_fw >> 16 & 0xff); else snprintf(b, sizeof b, DASH);
    phone_text(5, b); phone_text(6, V.host_version[0] ? V.host_version : DASH);
    phone_text(7, unit()); phone_text(8, g_alert ? "On" : "Off"); phone_text(9, temp(b, sizeof b, g_limit));
}
static int on_screen(void) { int s = phone_shown(); return s < 0 ? phone_focused() : s; }
static void show(double now, int fresh) {
    fs_get(&V); g_drawn = now;
    switch (g_page) {
    case PG_NOW: show_now(); break;
    case PG_HISTORY: show_history(now, fresh); break;
    case PG_RUNNING: show_running(); break;
    case PG_SYSTEM: show_system(); break;
    default: break;                                     // (About)
    }
}
static void watch(void) { fs_watch(!on_screen() ? FS_HIDDEN : g_page == PG_RUNNING ? FS_LISTING : FS_SHOWN); }

// ---- the log: what the app costs, and what the PC can't show ----
static void log_costs(double now) {
    static double used, at; double u = cpu_used();
    if (at > 0 && now > at) phone_log("cost: %.3f %% of one CPU over %.0f s%s", (u - used) * 100 / (now - at), now - at, on_screen() ? ", on screen now" : "");
    used = u; at = now; g_log_at = now + 600;
}
static void log_game(void) {                            // once a game, with the app on screen
    if (g_logged_game || V.mem_game_mb <= 0 || V.load_pct == FS_NONE) return;
    g_logged_game = 1;
    phone_log("in game: cpu %d chip %d C, fan %d %%, load %d %%, gpu %d cpu %d mW, memory %d MB: direct %d of %d (%d in its map), the rest %d", V.cpu_c, V.soc_c, V.fan_pct, V.load_pct,
              V.gpu_mw, V.cpu_mw, V.mem_game_mb, V.mem.direct_mb, V.mem.pool_mb, V.mem.mapped_mb, V.mem.rest_mb);
}
static void log_names(void) {                           // once: were the apps told apart?
    static int done; if (done || V.list_at <= 0) return;
    int named = 0, apps = 0, nameless = 0; done = 1;
    for (int i = 0; i < V.list.n; i++) { named += V.list.row[i].kind == FS_APP; nameless += !V.list.row[i].name[0]; }
    static struct fs_app a[FS_APPS]; int n = fs_apps_read("/data/fruitbasket", a, FS_APPS);
    for (int i = 0; i < n; i++) apps += a[i].has_token;
    for (int i = 0; i < V.list.n; i++) {
        const struct fs_row *r = &V.list.row[i];
        if (r->kind == FS_APP) phone_log("  pid %d: %s", r->pid, r->name);
    }
    phone_log("running: %d of %d apps named, %d payloads without a name", named, apps, nameless);
}

void app_init(void) {
    struct fs_ops o; ops_make(&o); fs_init(&o); g_fw = firmware();
    g_f = phone_pref_int("fahrenheit", 0) != 0; g_alert = phone_pref_int("alert", 0) != 0; g_hour = phone_pref_int("hour", 1) != 0;
    g_limit = phone_pref_int("limit", 85); if (g_limit < LIMIT_LOW || g_limit > LIMIT_HIGH) g_limit = 85;
    fs_alert_set(g_alert, g_limit); phone_int(1, 100); list_waiting();
    phone_log("firmware %08x; missing:%s%s%s%s%s%s", g_fw, o.cpu_temp ? "" : " cpu", o.soc_temp ? "" : " chip", o.fan ? "" : " fan", o.power ? "" : " power", o.pool && o.block ? "" : " memory",
              o.threads && o.thread_name ? "" : " load");
    if (worker_start()) phone_log("no worker thread: nothing will be read");
    g_log_at = phone_now() + 60;
}
void app_stop(void) { fs_stop(); }

void app_tick(double now) {
    int hot = fs_alert_take(); if (hot) g_hot = hot;
    if (g_hot) {                                        // (one popup in 3 seconds: tried again until it is out)
        char m[96], t[24]; snprintf(m, sizeof m, "FruitStats: the PS5 is at %s.", temp(t, sizeof t, g_hot));
        int rc = phone_notify(m); if (rc != -2) { if (rc) phone_log("alert not shown: %d", rc); g_hot = 0; }
    }
    watch();
    if (now >= g_log_at) log_costs(now);
    if (on_screen() && (now - g_drawn >= 0.5 || now < g_drawn)) { show(now, 0); log_game(); log_names(); }
}
static void option(const char *key, int v) { phone_pref_set_int(key, v); fs_alert_set(g_alert, g_limit); show(phone_now(), 1); }
void app_event(int ev) {
    double now = phone_now();
    if (ev >= PHONE_EV_PAGE(0) && ev < PHONE_EV_PAGE(16)) { g_page = ev - PHONE_EV_PAGE(0); g_list_arm = g_page == PG_RUNNING; watch(); show(now, 1); return; }
    if (ev == PHONE_EV_SHOWN) { if (g_page == PG_RUNNING) g_list_arm = 1; watch(); show(now, 1); return; }
    if (ev == PHONE_EV_HIDDEN) { watch(); return; }
    if (ev == PHONE_EV_GAME) { g_logged_game = 0; return; }
    int left = PHONE_EV_IS_LEFT(ev); if (left) ev &= ~PHONE_EV_LEFT;
    switch (ev) {
    case EV_ST_SHORT: g_hour = 0; option("hour", 0); break;
    case EV_ST_LONG: g_hour = 1; option("hour", 1); break;
    case EV_ST_UNITS: g_f = !g_f; option("fahrenheit", g_f); break;
    case EV_ST_ALERT: g_alert = !g_alert; if (!g_alert) g_hot = 0; option("alert", g_alert); break;
    case EV_ST_LIMIT:
        g_limit += left ? -5 : 5;
        if (g_limit > LIMIT_HIGH) g_limit = LIMIT_LOW;
        if (g_limit < LIMIT_LOW) g_limit = LIMIT_HIGH;
        option("limit", g_limit); break;
    default: break;
    }
}
