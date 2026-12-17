// chart.h - the History tab's picture: CPU and chip temperature above, the fan below. Two square textures side by side.
#pragma once
#include <stdint.h>
#include "sensors.h"
#define CH_SIDE 128
#define CH_W (2 * CH_SIDE)
#define CH_H CH_SIDE
#define CH_LOW 20               // the temperature scale, in C: layout.py puts its labels beside these lines
#define CH_HIGH 100
#define CH_TEMP_H 86            // rows of the temperature part; the fan's (0 to 100 %) start at CH_FAN_Y
#define CH_FAN_Y 94
void chart_draw(const struct fs_point *p, int n, uint8_t rgbx[CH_H][CH_W][4]);      // p: oldest first
void chart_pack(uint8_t rgbx[CH_H][CH_W][4], int half, uint8_t out[CH_SIDE * CH_SIDE]);   // half 0 left, 1 right
