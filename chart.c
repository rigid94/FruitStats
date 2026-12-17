// chart.c - see chart.h. Lines with soft edges: each pixel takes a line's colour by how near it is. A missing reading
// breaks the line; nothing is drawn across it.
#include "chart.h"
#include "bc7.h"
#include <math.h>
#include <string.h>

static const uint8_t CPU[3] = { 232, 72, 72 }, SOC[3] = { 76, 157, 255 }, FAN[3] = { 126, 200, 80 };   // layout.py's dots

static void dot(uint8_t (*o)[CH_W][4], int x, int y, const uint8_t c[3], float a) {
    if (x < 0 || y < 0 || x >= CH_W || y >= CH_H || a <= 0) return;
    if (a > 1) a = 1;
    for (int i = 0; i < 3; i++) { float v = o[y][x][i]; o[y][x][i] = (uint8_t)(v + ((float)c[i] - v) * a + 0.5f); }
}
static void line(float cover[CH_H][CH_W], float x0, float y0, float x1, float y1, float r) {   // the nearest segment counts
    int ax = (int)(fminf(x0, x1) - r - 1), bx = (int)(fmaxf(x0, x1) + r + 2), ay = (int)(fminf(y0, y1) - r - 1), by = (int)(fmaxf(y0, y1) + r + 2);
    float dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
    for (int y = ay < 0 ? 0 : ay; y <= by && y < CH_H; y++) for (int x = ax < 0 ? 0 : ax; x <= bx && x < CH_W; x++) {
        float px = (float)x - x0, py = (float)y - y0, t = l > 0 ? (px * dx + py * dy) / l : 0; t = t < 0 ? 0 : t > 1 ? 1 : t;
        float a = r + 0.5f - hypotf(px - t * dx, py - t * dy);
        if (a > cover[y][x]) cover[y][x] = a;
    }
}
static int value(const struct fs_point *p, int what) { return what == 0 ? p->cpu : what == 1 ? p->soc : p->fan; }
static float height(int v, int what) {
    float lo = what == 2 ? 0 : CH_LOW, hi = what == 2 ? 100 : CH_HIGH, top = what == 2 ? CH_FAN_Y : 2, bot = what == 2 ? CH_H - 3 : CH_TEMP_H - 1;
    float f = ((float)v - lo) / (hi - lo); f = f < 0 ? 0 : f > 1 ? 1 : f;
    return bot - f * (bot - top);
}
void chart_draw(const struct fs_point *p, int n, uint8_t o[CH_H][CH_W][4]) {
    static float cover[CH_H][CH_W];                     // (one caller: the phone's loop)
    static const uint8_t GRID[3] = { 46, 48, 54 };
    memset(o, 0, CH_H * CH_W * 4);
    for (int x = 0; x < CH_W; x++) {
        for (int t = CH_LOW; t <= CH_HIGH; t += 20) dot(o, x, (int)(height(t, 0) + 0.5f), GRID, t % 40 == 20 ? 1 : 0.5f);
        dot(o, x, CH_H - 3, GRID, 1); dot(o, x, CH_FAN_Y, GRID, 0.5f);
    }
    if (n < 2) return;
    float step = (float)(CH_W - 5) / (float)(n - 1);
    for (int what = 2; what >= 0; what--) {             // the CPU's on top
        const uint8_t *c = what == 0 ? CPU : what == 1 ? SOC : FAN; memset(cover, 0, sizeof cover);
        for (int i = 0; i < n; i++) {
            int v = value(&p[i], what); if (v == FS_NONE) continue;
            int next = i + 1 < n ? value(&p[i + 1], what) : FS_NONE, alone = next == FS_NONE && (i == 0 || value(&p[i - 1], what) == FS_NONE);
            float x = 2 + step * (float)i, y = height(v, what);
            if (next != FS_NONE) line(cover, x, y, x + step, height(next, what), 0.9f);
            else if (alone) line(cover, x, y, x, y, 1.4f);
        }
        for (int y = 0; y < CH_H; y++) for (int x = 0; x < CH_W; x++) dot(o, x, y, c, cover[y][x]);
    }
}
void chart_pack(uint8_t o[CH_H][CH_W][4], int half, uint8_t out[CH_SIDE * CH_SIDE]) {
    fs_bc7_pack(&o[0][half ? CH_SIDE : 0][0], CH_W * 4, CH_SIDE, out);
}
