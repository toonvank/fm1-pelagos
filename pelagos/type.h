/* SPDX-License-Identifier: GPL-3.0-only */
/* Smooth proportional text and ring gauges, drawn into the canvas of gfx.c. */
#pragma once

typedef struct {
    uint16_t at, advance;             /* bytes into the data; 1/16 pixel */
    int8_t x, y;                      /* 1/16 pixel, whole pixels */
    uint8_t w, h;
} Glyph;
typedef struct {
    const Glyph *glyph;
    const uint8_t *data;
    uint8_t first, last;
} Face;
#include "type_data.h"

static const Glyph *letter(const Face *f, char c)
{
    uint32_t i = (uint8_t)c;
    if (i > f->last && i >= 'a' && i <= 'z') i -= 32u;
    return &f->glyph[i < f->first || i > f->last ? 0 : i - f->first];
}

static int32_t measure(const Face *f, const char *s, int32_t space)      /* in 1/16 pixel */
{
    int32_t w = 0;
    for (; *s; s++) w += letter(f, *s)->advance + (s[1] ? space : 0);
    return w;
}

static inline void blend(uint16_t *p, Col c, int32_t t)                  /* t 0..256 */
{
    uint32_t v = swap16(*p);
    int32_t r = (int32_t)(v >> 11), g = (int32_t)(v >> 5 & 63u), b = (int32_t)(v & 31u);
    r += (((int32_t)(c >> 19 & 31u) - r) * t + 128) >> 8;
    g += (((int32_t)(c >> 10 & 63u) - g) * t + 128) >> 8;
    b += (((int32_t)(c >> 3 & 31u) - b) * t + 128) >> 8;
    *p = swap16((uint32_t)(r << 11 | g << 5 | b));
}

/* x and space are in 1/16 pixel. fine keeps the fraction, for letters that drift; without it
 * every letter sits on a whole pixel and stays sharp. Returns the end. */
static int32_t ink(int32_t x, int32_t y, const Face *f, const char *s, Col c, int32_t space, int32_t alpha, int fine)
{
    for (y += cv_oy; *s; s++) {
        const Glyph *g = letter(f, *s);
        int32_t place = x + g->x + (fine ? 0 : 8), part = fine ? place & 15 : 0, px = place >> 4;
        uint32_t stride = (g->w + 1u) / 2u;
        for (int32_t j = 0; j < g->h; j++) {
            int32_t row = y + g->y + j, before = 0;
            if (row < 0 || row >= (int32_t)cv_h) continue;
            const uint8_t *d = f->data + g->at + (uint32_t)j * stride;
            for (int32_t i = 0; i <= g->w; i++) {
                int32_t now = i < g->w ? (i & 1 ? d[i >> 1] & 15 : d[i >> 1] >> 4) : 0;
                int32_t t = (now * (16 - part) + before * part) * alpha / 240;
                before = now;
                if (t && px + i >= 0 && px + i < (int32_t)cv_w) blend(cv_px + row * (int32_t)cv_w + px + i, c, t);
            }
        }
        x += g->advance + space;
    }
    return x;
}

/* 4096 = a turn, clockwise from the right */
static int32_t bearing(int32_t x, int32_t y)
{
    int32_t a = x < 0 ? -x : x, b = y < 0 ? -y : y, steep = b > a;
    int32_t z = a | b ? (steep ? a : b) * 256 / (steep ? b : a) : 0;
    int32_t t = z * (512 + 178 * (256 - z) / 256) / 256;
    if (steep) t = 1024 - t;
    if (x < 0) t = 2048 - t;
    return (y < 0 ? 4096 - t : t) & 4095;
}

/* A gauge of three quarters of a turn, open at the bottom. value 0..100 */
static void ring(int32_t cx, int32_t cy, int32_t r, int32_t value, Col c, Col track, Col dot)
{
    int32_t end = 3072 * value / 100, way = 1536 + end;
    int32_t ex = r * turn((uint32_t)way + 1024u) * 8 / 255, ey = r * turn((uint32_t)way) * 8 / 255;
    for (int32_t y = -r - 3; y <= r + 3; y++)
        for (int32_t x = -r - 3; x <= r + 3; x++) {
            int32_t off = root(64 * (x * x + y * y)) - 8 * r;               /* 1/8 pixel from the circle */
            if (off < 0) off = -off;
            if (off > 28 || (uint32_t)(cx + x) >= cv_w || (uint32_t)(cy + y) >= cv_h) continue;
            uint16_t *p = cv_px + (cy + y) * (int32_t)cv_w + cx + x;
            int32_t a = (bearing(x, y) - 1536) & 4095, thin = clampi(10 - off, 0, 8) * 32, wide = clampi(15 - off, 0, 8) * 32;
            if (a <= 3072) blend(p, track, thin);
            if (a <= end) blend(p, mix(mix(0, c, 90), c, end ? a * 256 / end : 256), wide);
            int32_t dx = 8 * x - ex, dy = 8 * y - ey, d2 = dx * dx + dy * dy;
            if (d2 < 28 * 28) blend(p, dot, clampi(24 - root(d2), 0, 8) * 32);
        }
}
