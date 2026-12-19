// The screens on the PC: app.c against FruitBasket's desktop phone and the made-up console of fake_ps5.c.
#include "testkit.h"
#include <stdlib.h>
#include <string.h>
#include "phone.h"
static char pop[96]; static int npop, pop_rc;
static int test_notify(const char *m) { if (pop_rc) return pop_rc; snprintf(pop, sizeof pop, "%s", m); npop++; return 0; }
static struct fs_ops FO; static char root[64];
static void ops_make(struct fs_ops *o) { *o = FO; }
static int worker_start(void) { return 0; }              // (the test steps the worker itself)
static uint32_t firmware(void) { return 0x13600007; }
static double cpu_used(void) { return 0; }
#define phone_notify test_notify
#include "../app.c"
#include "phone_desktop.h"
#include "../bc7.h"
static const struct desktop_screen *S;
static void run(double s) { for (; s > 0.001; s -= 0.2) { fake_run(0.2); desktop_advance(200); } }
static void page(int n) { desktop_event(PHONE_EV_PAGE(n)); run(1); }
#define T(i, want) CHECK(!strcmp(S->texts[i], want), "text %d is '%s'", i, S->texts[i])
static unsigned char recs[60 * 1096];

static void now_page(void) {
    page(0); run(4);
    T(0, "50°C"); T(1, "48°C"); T(2, "50%"); T(4, "25%"); T(6, "10.0 GB reserved"); T(7, "90 W"); T(8, "20 W"); T(9, "Updated every second.");
    CHECK(S->ints[0] == 50 && S->ints[1] == 100 && S->ints[4] == 25, "%d %d", S->ints[0], S->ints[4]);
    F.game = 0; F.mw[0] = 2786; F.rc_cpu = -1; run(31); T(6, "No game"); T(7, "2.8 W"); T(0, "--");
    F.rc_fan = F.rc_map = F.rc_power = F.rc_threads = -1; F.game = 40; run(31); T(2, "--"); T(4, "--"); T(6, "--"); T(7, "--"); T(8, "--"); T(1, "48°C"); CHECK(S->ints[0] == 0, "no bar without a value");
    F.rc_fan = F.rc_map = F.rc_power = F.rc_threads = F.rc_cpu = 0; run(31); T(0, "50°C");
}
static void history_page(void) {
    static uint8_t a[16384], rgb[128 * 128 * 3];
    page(1); T(1, "50 to 50°C"); T(5, "50%"); T(6, "50 to 50%"); T(7, "100°C"); T(8, "60°C"); T(9, "20°C"); CHECK(S->ints[2] == 1, "the hour first");
    CHECK(S->pictures[PIC_CHART0].data && S->pictures[PIC_CHART1].size == 16384, "pictures");
    F.cpu = 80; run(30); T(0, "80°C"); T(1, "50 to 80°C"); memcpy(a, S->pictures[PIC_CHART1].data, 16384);
    fs_bc7_unpack(a, 128, rgb); int red = 0, blue = 0, green = 0;
    for (int i = 0; i < 128 * 128; i++) { uint8_t *p = rgb + i * 3; red += p[0] > 160 && p[1] < 110; blue += p[2] > 180 && p[0] < 120; green += p[1] > 140 && p[2] < 120; }
    CHECK(red > 3 && blue > 3 && green > 3, "three lines: %d %d %d", red, blue, green);
    desktop_event(EV_ST_SHORT); CHECK(S->ints[2] == 0 && memcmp(a, S->pictures[PIC_CHART1].data, 16384), "10 minutes: drawn at once");
    desktop_event(EV_ST_UNITS); T(0, "176°F"); T(1, "122 to 176°F"); T(7, "212°F"); T(9, "68°F"); desktop_event(EV_ST_UNITS); desktop_event(EV_ST_LONG); F.cpu = 50;
}
static void running_page(void) {
    size_t n = 0; n += rec(recs + n, 1096, 900, "payload.elf", F.wall - 4000, 640); n += rec(recs + n, 1096, 40, "eboot.bin", F.wall - 60, 524288);
    n += rec(recs + n, 1096, 21, "payload.elf", F.wall - 5, 256); n += rec(recs + n, 1096, 20, "ftpsrv.elf", F.wall - 90000, 256); F.recs = recs; F.rlen = n;
    phone_list_focus(0, 9); page(2); run(1); CHECK(S->row_count == 4, "%d rows", S->row_count);
    CHECK(S->row_focus == 0, "the selector on the first row: %d", S->row_focus);
    CHECK(!strcmp(S->rows[0].title, "FruitStats") && !strcmp(S->rows[0].subtitle, "This app, 10 MB, for 1 h 6 min"), "'%s' '%s'", S->rows[0].title, S->rows[0].subtitle);
    CHECK(!strcmp(S->rows[1].title, "Game") && !strcmp(S->rows[1].subtitle, "Game, 10.0 GB, for 1 min"), "'%s'", S->rows[1].subtitle);
    CHECK(!strcmp(S->rows[2].title, "ftpsrv.elf") && !strcmp(S->rows[2].subtitle, "Payload, 4 MB, for 1 d 1 h"), "'%s'", S->rows[2].subtitle);
    CHECK(!strcmp(S->rows[3].title, "Unnamed payload, pid 21"), "'%s'", S->rows[3].title);
    n = 0; for (int i = 0; i < 40; i++) n += rec(recs + n, 1096, 100 + i, "many.elf", F.wall - 5, 1);
    phone_list_focus(0, 5);   /* (the user moved down) */
    F.rlen = n; run(4); CHECK(S->row_count == 32 && !strcmp(S->rows[31].title, "And 9 more"), "%d, '%s'", S->row_count, S->rows[31].title);
    CHECK(S->row_focus == 5, "a later update leaves the selector: %d", S->row_focus);
    n = 0; for (int i = 0; i < 32; i++) n += rec(recs + n, 1096, 100 + i, "many.elf", F.wall - 5, 1);
    F.rlen = n; run(4); CHECK(S->row_count == 32 && !strcmp(S->rows[31].title, "many.elf"), "32 just fit: '%s'", S->rows[31].title);
}
static void system_page(void) {
    page(3); T(0, "0 of 0 GB"); T(1, "None"); T(2, "None"); T(4, "1 h 0 min"); T(5, "13.60"); T(6, "0.3.1"); T(7, "°C"); T(8, "Off"); T(9, "85°C");
    desktop_event(EV_ST_LIMIT); desktop_event(EV_ST_LIMIT); T(9, "95°C"); desktop_event(EV_ST_LIMIT); T(9, "70°C");
    desktop_event(PHONE_EV_LEFT | EV_ST_LIMIT); T(9, "95°C"); desktop_event(PHONE_EV_LEFT | EV_ST_LIMIT); desktop_event(PHONE_EV_LEFT | EV_ST_LIMIT); T(9, "85°C");
    F.cpu = 90; run(60); CHECK(npop == 0, "no alert while it is off"); desktop_event(EV_ST_ALERT); T(8, "On");
    pop_rc = -2; run(5); CHECK(npop == 0, "held back"); pop_rc = 0; run(1); CHECK(npop == 1 && strstr(pop, "90°C"), "%d '%s'", npop, pop);
    run(60); CHECK(npop == 1, "once"); desktop_event(EV_ST_ALERT); F.cpu = 50;
}
static void hidden(void) {
    page(2); desktop_phone(1, 1, 0); run(1); int f = F.calls_fast, p = F.calls_procs, t = F.calls_threads; run(60);
    CHECK(F.calls_fast - f <= 7 && F.calls_procs == p && F.calls_threads == t, "off the phone: %d", F.calls_fast - f);
    desktop_phone(1, 1, 1); run(1); CHECK(F.calls_procs > p, "and back on the list");
    page(0); p = F.calls_procs; run(10); CHECK(F.calls_procs == p, "no list on another page"); page(15);
}
int main(void) {
    char p[256], d[] = "/tmp/fsuiXXXXXX"; if (!mkdtemp(d)) return 1;
    snprintf(root, sizeof root, "%s", d);
    snprintf(p, sizeof p, "mkdir %s/phoned; printf 'fruitbasket\\tFruitBasket\\t0.3.1\\nfruitstats\\tFruitStats\\t0.1\\n' > %s/phoned/apps", d, d); if (system(p)) return 1;
    fake_reset(&FO, root); for (int l = 0; l < 16; l++) F.busy[l] = 0.25;
    S = desktop_screen(); desktop_caps(~0u); desktop_start(); desktop_phone(1, 1, 1);
    now_page(); history_page(); running_page(); system_page(); hidden(); desktop_stop();
    snprintf(p, sizeof p, "rm -rf %s", d); (void)!system(p); return REPORT("screens");
}
