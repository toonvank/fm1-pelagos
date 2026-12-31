/* SPDX-License-Identifier: GPL-3.0-only */
/* Sixteen moving pictures, all drawn from code: no bitmaps. The first twelve belong to the sounds.
 *
 * A picture is 240 x 144 pixels and is drawn in six strips, one per pass of the main loop,
 * so a key never waits for the screen. Everything a frame depends on is fixed in View when
 * its first strip is drawn. Colours are 0xRRGGBB until they are packed, with an ordered
 * dither: without it the dark skies show bands on a 16-bit screen. The build's register
 * check reads 0x04.... and 0x05.... as hardware addresses, so the darkest colours start at 0x06. */
#pragma once

enum { W = 240, H = 144, STRIP = 24, STRIPS = H / STRIP };
/* The list of pictures is in weather.h: each has a sound too. */

typedef struct {
    uint32_t ms, level;               /* level: how loud it is, 0..255 */
    uint32_t serial, keys, chord;     /* notes so far; keys held and kept, bit 0 is the lowest */
    uint32_t since;                   /* ms since this sound was chosen */
    uint8_t scene, sound, note, touch;
    uint8_t zoom, x, y, scan;         /* the camera: 1 is the whole picture; scan draws the scanner's grid */
    uint8_t film;                     /* nobody is playing: more happens by itself */
    uint8_t root;                     /* the kept chord's lowest note, 0 is C; 12 without one */
    uint16_t dusk, swing;             /* how far the evening is, to 1024; the metronome, 4096 a swing */
    uint16_t flash, bolt;             /* lightning, 0..256, and which bolt it is */
    uint8_t wet, strike;              /* how hard it rains; the key that called the lightning down */
    uint8_t tone, hall;               /* the knobs: the light in the picture, and the mist; 0 is as it is drawn */
    uint32_t beat;                    /* half notes of the pulse; the film moves with them */
    const char *title;
} View;

typedef uint32_t Col;
static int32_t top;                                  /* the first row of this strip */
static uint8_t skyline[3][256], distance[256];
static struct { uint32_t born; uint8_t place, live; } spark[6];   /* fire, signs, doves */
static uint32_t spark_next, serial_seen, beat_seen, scene_seen = 99, cuts;

static const uint8_t DITHER[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};

static int32_t turn(uint32_t t) { return sinus[(t >> 2) & 1023u] >> 7; }      /* 4096 = a turn; +-255 */
static uint32_t scatter(uint32_t n)
{
    n = (n ^ (n >> 15)) * 2654435761u;
    n = (n ^ (n >> 13)) * 3266489917u;
    return n ^ (n >> 16);
}

static Col mix(Col a, Col b, int32_t t)              /* t 0..256 */
{
    uint32_t u = (uint32_t)clampi(t, 0, 256), v = 256u - u;
    return (((a & 0xff00ffu) * v + (b & 0xff00ffu) * u) >> 8 & 0xff00ffu)
           | (((a >> 8 & 255u) * v + (b >> 8 & 255u) * u) & 0xff00u);
}

static inline uint16_t pack(Col c, uint32_t d)
{
    uint32_t r = (c >> 16) + d, g = (c >> 8 & 255u) + (d >> 1), b = (c & 255u) + d;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    return swap16(RGB(r, g, b));
}

static inline uint16_t *at(int32_t x, int32_t y) { return cv_px + (y - top) * W + x; }

/* Light adds up: glows, rain, beams. */
static inline void add(uint16_t *p, Col c, uint32_t t, uint32_t d)
{
    uint32_t v = swap16(*p);
    uint32_t r = (v >> 11) + (((c >> 16) * t + (d << 8)) >> 11);
    uint32_t g = (v >> 5 & 63u) + (((c >> 8 & 255u) * t + (d << 7)) >> 10);
    uint32_t b = (v & 31u) + (((c & 255u) * t + (d << 8)) >> 11);
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    *p = swap16(r << 11 | g << 5 | b);
}

static void row_fill(int32_t y, Col c)
{
    const uint8_t *d = DITHER[y & 3];
    uint16_t p0 = pack(c, d[0]), p1 = pack(c, d[1]), p2 = pack(c, d[2]), p3 = pack(c, d[3]);
    uint16_t *p = at(0, y);
    for (int32_t x = 0; x < W; x += 4, p += 4) { p[0] = p0; p[1] = p1; p[2] = p2; p[3] = p3; }
}

/* A sky through three colours, the middle one at row m. */
static void sky(Col a, Col b, Col c, int32_t m)
{
    for (int32_t y = top; y < top + STRIP; y++)
        row_fill(y, y < m ? mix(a, b, y * 256 / m) : mix(b, c, (y - m) * 256 / (H - m)));
}

static void box(int32_t x, int32_t y, int32_t w, int32_t h, Col c)
{
    int32_t x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < top) y = top;
    if (x1 > W) x1 = W;
    if (y1 > top + STRIP) y1 = top + STRIP;
    for (; y < y1; y++) {
        uint16_t *p = at(0, y);
        const uint8_t *d = DITHER[y & 3];
        for (int32_t i = x; i < x1; i++) p[i] = pack(c, d[i & 3]);
    }
}

static int32_t root(int32_t n)
{
    int32_t r = 0;
    for (int32_t bit = 128; bit; bit >>= 1)
        if ((r + bit) * (r + bit) <= n) r += bit;
    return r;
}

#include "type.h"

static void disc(int32_t cx, int32_t cy, int32_t r, Col c, int32_t floor)
{
    for (int32_t y = cy - r < top ? top : cy - r; y <= cy + r && y < top + STRIP && y < floor; y++) {
        int32_t half = root(r * r - (y - cy) * (y - cy));
        box(cx - half, y, 2 * half + 1, 1, c);
    }
}

static void limb(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t thick, Col c)
{
    int32_t dx = x1 - x0, dy = y1 - y0, n = dx < 0 ? -dx : dx, m = dy < 0 ? -dy : dy;
    if (m > n) n = m;
    if ((y0 < y1 ? y0 : y1) > top + STRIP || (y0 > y1 ? y0 : y1) + thick < top) return;
    for (int32_t i = 0; i <= n; i++) box(x0 + (n ? dx * i / n : 0), y0 + (n ? dy * i / n : 0), thick, thick, c);
}

static void glow(int32_t cx, int32_t cy, int32_t r, Col c, int32_t power)     /* power 0..256 */
{
    if (power <= 0 || r <= 0) return;
    int32_t square = r * r, scale = 65536 / square;
    for (int32_t y = cy - r < top ? top : cy - r; y <= cy + r && y < top + STRIP; y++) {
        int32_t rest = square - (y - cy) * (y - cy);
        if (rest <= 0) continue;
        int32_t half = root(rest), x = cx - half < 0 ? 0 : cx - half, end = cx + half < W ? cx + half : W - 1;
        const uint8_t *d = DITHER[y & 3];
        for (uint16_t *p = at(x, y); x <= end; x++, p++) {
            int32_t t = (rest - (x - cx) * (x - cx)) * scale >> 8;
            t = (t * t >> 8) * power >> 8;
            if (t > 0) add(p, c, (uint32_t)t, d[x & 3]);
        }
    }
}

/* A beam of light from (x, y), leaning `lean` / 256 pixels a row, `widen` / 256 wider a row. */
static void beam(int32_t x, int32_t y0, int32_t y1, int32_t lean, int32_t widen, Col c, int32_t power)
{
    int32_t from = y0 < y1 ? y0 : y1, to = y0 < y1 ? y1 : y0;
    for (int32_t y = from < top ? top : from; y < to && y < top + STRIP; y++) {
        int32_t far = y > y0 ? y - y0 : y0 - y, mid = x + far * lean / 256, half = 1 + far * widen / 256;
        int32_t t = power - power * far / (to - from + 1);
        const uint8_t *d = DITHER[y & 3];
        for (int32_t i = mid - half < 0 ? 0 : mid - half; i <= mid + half && i < W; i++) {
            int32_t edge = i < mid ? mid - i : i - mid;
            add(at(i, y), c, (uint32_t)(t * (half + 1 - edge) / (half + 1)), d[i & 3]);
        }
    }
}

static void rain(uint32_t ms, uint32_t drops, int32_t slant, Col c, uint32_t power)
{
    for (uint32_t i = 0; i < drops; i++) {
        uint32_t h = scatter(i + 77u), speed = 230u + (h & 127u);
        uint32_t fall = (ms * speed >> 10) + (h >> 8 & 255u), pass = fall / 176u;
        int32_t y = (int32_t)(fall % 176u) - 20, length = 6 + (int32_t)(h >> 28);
        if (y + length <= top || y >= top + STRIP) continue;
        int32_t x = (int32_t)((scatter(h + pass) >> 8) % (W + 50u)) + slant * y / 64 - 25;
        for (int32_t j = 0; j < length; j++) {
            int32_t yy = y + j, xx = x + slant * j / 64;
            if (yy >= top && yy < top + STRIP && xx >= 0 && xx < W)
                add(at(xx, yy), c, power * (uint32_t)(j + 2) / (uint32_t)length, 0);
        }
    }
}

/* Where a note is in a picture: low on the left, high on the right. */
static int32_t across(uint32_t place) { return 18 + (int32_t)((place + 7u) % 60u) * 204 / 59; }

static void flyer(int32_t x, int32_t y, int32_t way, uint32_t ms, int32_t big)
{
    if (x < -40 || x > W + 40) return;
    box(x - 5 * big, y, 10 * big, 2 * big, 0x0a0c12);
    box(x - 2 * big, y - big, 5 * big, big, 0x182028);
    beam(x + way * 5 * big, y + big, y + 30 * big, way * 150, 70, 0xcfe4ff, 66);
    glow(x + way * 6 * big, y + big, 6 * big, 0xe8f4ff, 220);
    glow(x - way * 6 * big, y + big, 5 * big, 0xff3020, ms / 160u % 5u < 2u ? 256 : 90);
    if (ms / 90u % 9u == 0u) glow(x, y - 2 * big, 9 * big, 0x60a0ff, 220);
}

/* ---- the skyline: three layers of towers in a loop of 256 columns */
static void build_city(void)
{
    static const uint8_t low[3] = {44, 26, 8}, span[3] = {36, 56, 60};
    uint32_t seed = 2019u;
    for (uint32_t layer = 0; layer < 3u; layer++)
        for (uint32_t x = 0; x < 256u;) {
            uint32_t h = scatter(seed++), width = 7u + (h & 15u) + layer * 3u;
            uint32_t tall = low[layer] + (h >> 8) % span[layer];
            if (layer == 2u && (h >> 20 & 3u) < 2u) tall = 5u + (h >> 24 & 7u);
            for (uint32_t i = 0; i < width && x < 256u; i++, x++) {
                uint32_t step = i < 2u || i + 3u > width ? (h >> 16 & 7u) : 0u;      /* set-backs */
                skyline[layer][x] = (uint8_t)(tall - (step < tall ? step : 0u));
                if (i == width / 2u && (h >> 27 & 3u) == 0u) skyline[layer][x] = (uint8_t)(tall + 12u);
            }
        }
    for (uint32_t i = 0; i < 256u; i++) distance[i] = (uint8_t)root((int32_t)i * 16);
}

static void city(uint32_t layer, uint32_t offset, Col body, Col haze, uint32_t density, uint32_t ms)
{
    static const Col LIGHT[4] = {0xffb458, 0xffd890, 0xff8c3c, 0x9adcf0};
    uint16_t fill[STRIP][4];
    for (int32_t j = 0; j < STRIP; j++) {
        Col c = mix(body, haze, (top + j - 50) * 256 / 110);
        for (int32_t i = 0; i < 4; i++) fill[j][i] = pack(c, DITHER[(top + j) & 3][i]);
    }
    for (int32_t x = 0; x < W; x++) {
        uint32_t world = ((uint32_t)x + offset) & 255u;
        int32_t roof = H - skyline[layer][world], j = roof > top ? roof - top : 0;
        for (; j < STRIP; j++) {
            uint16_t p = fill[j][x & 3];
            int32_t y = top + j;
            if (world % 3u == 1u && (y & 3) == 1 && y > roof + 2) {
                uint32_t h = scatter(world * 311u + (uint32_t)y * 7u + layer * 9001u);
                if ((h & 255u) < density && ((h >> 8 & 63u) || (ms / 700u + h) % 3u))
                    p = pack(mix(LIGHT[h >> 16 & 3u], haze, layer ? 40 : 120), 0);
            }
            cv_px[j * W + x] = p;
        }
    }
}

/* ---- 1. CITY BRASS: over the refineries. Every note sends up a ball of fire. */
static void scene_city(const View *v)
{
    static const uint8_t STACK[4] = {30, 92, 158, 220};
    int32_t heat = (int32_t)v->level;
    sky(0x06070e, mix(0x3a1c18, 0x6a2c18, heat), mix(0xb4541a, 0xff8a30, heat), 74);
    uint32_t far = v->ms / 150u, middle = v->ms / 75u, near = v->ms / 34u;
    city(0, far, 0x24141a, 0x9a4c1c, 70, v->ms);
    for (uint32_t i = 0; i < 6u; i++) {
        uint32_t age = v->ms - spark[i].born;
        if (!spark[i].live || age > 1500u) continue;
        int32_t x = (int32_t)((STACK[spark[i].place & 3u] - middle) & 255u) + 1, a = (int32_t)age;
        int32_t y = 62 - a / 34, r = 7 + a / 50, fade = 256 - a * 256 / 1500;
        glow(x, y + 6, r * 2 + 14, 0xff5a10, fade * 5 / 8);
        glow(x + turn(age * 3u) / 90, y, r, 0xff8c20, fade);
        glow(x, y + r / 3, r * 2 / 3, 0xfff0b0, fade - 40);
        glow(x - turn(age * 4u) / 80, y + r, r * 3 / 4, 0xffb030, fade - 60);
    }
    for (uint32_t i = 0; i < 4u; i++) {                /* the stacks, each with a pilot flame */
        int32_t x = (int32_t)((STACK[i] - middle) & 255u);
        box(x, 66, 3, 78, 0x120c10);
        glow(x + 1, 63 - heat / 40 - (int32_t)(v->ms / 70u + i) % 3, 6 + heat / 18, 0xff9030, 190 + turn(v->ms * 9u + i * 900u) / 5);
    }
    flyer((int32_t)(v->ms / 26u % 420u) - 70, 40 + turn(v->ms / 3u) / 50, 1, v->ms, 1);
    city(1, middle, 0x0e0a12, 0x4c2412, 62, v->ms);
    flyer(300 - (int32_t)((v->ms + 4000u) / 13u % 700u), 58 + turn(v->ms / 2u) / 36, -1, v->ms, 2);
    city(2, near, 0x020204, 0x0c0808, 26, v->ms);
}

/* ---- 2. SOLO HORN: an eye that watches a burning city. Pressure lights the pupil. */
static void scene_eye(const View *v)
{
    uint32_t look = scatter(v->ms / 1900u);
    int32_t cx = 120 + (int32_t)(look & 7u) - 4, cy = 74 + (int32_t)(look >> 4 & 3u) - 2;
    uint32_t blink = v->ms % 6100u;
    int32_t open = blink < 130u ? 256 - (int32_t)blink * 2 : blink < 330u ? (int32_t)(blink - 130u) * 5 / 4 : 256;
    int32_t pupil = 12 + (int32_t)(v->level >> 5) + turn(v->ms / 2u) / 200, shine = v->touch * 2;
    for (int32_t y = top; y < top + STRIP; y++) {
        uint16_t *p = at(0, y);
        const uint8_t *d = DITHER[y & 3];
        for (int32_t x = 0; x < W; x++) {
            int32_t sx = x - 120, dx = x - cx, dy = y - cy;
            int32_t arch = 256 - sx * sx * 256 / (116 * 116);
            int32_t up = 76 - (54 * open >> 8) * arch / 256, down = 76 + (34 * (open + 40) >> 8) * arch / 256;
            Col c;
            if (arch <= 0 || y < up || y > down) {             /* skin, with a fold over the lid */
                int32_t gap = y < up ? up - y : y - down;
                int32_t light = clampi(150 - gap * 2 - (sx < 0 ? -sx : sx) / 2, 0, 200);
                c = mix(0x080506, 0x6e3c2c, light + (int32_t)(v->level >> 3));
                if (y < up && gap > 11 && gap < 15) c = mix(c, 0x080406, 130);
                if (y < up && gap < 3) c = 0x060304;
                else if (y < up && gap < 11 && ((x + gap * sx / 90) % 7 == 0)) c = 0x060404;   /* lashes */
            } else {
                int32_t rr = dx * dx + dy * dy, lid = y - up;
                if (rr >= 46 * 46) c = mix(0x20262c, 0xb8b4b0, 220 - (sx < 0 ? -sx : sx) * 2);
                else {
                    int32_t r = distance[rr >> 4], ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
                    int32_t angle = ax > ay ? 64 * ay / (ax + 1) : 128 - 64 * ax / (ay + 1);
                    if (dx < 0) angle = 256 - angle;
                    if (dy < 0) angle = 512 - angle;
                    uint32_t fibre = scatter((uint32_t)angle / 3u) & 127u;
                    if (r <= pupil) c = mix(0x020203, 0xff5a18, shine - r * 4);
                    else {
                        c = mix(0xc88a30, 0x2a8c98, (r - pupil) * 256 / (40 - pupil / 2));
                        c = mix(0x06141c, c, 110 + (int32_t)fibre + shine / 4);
                        if (r > 40) c = mix(c, 0x06080c, (r - 40) * 46);
                    }
                }
                if (lid < 12) c = mix(c, 0x060406, 200 - lid * 16);                /* the lid's shadow */
            }
            p[x] = pack(c, d[x & 3]);
        }
    }
    if (open < 200) return;
    for (int32_t i = 0; i < 17; i++) {                 /* the city's lights, bent around the eye */
        int32_t dx = (i - 8) * 5, y = cy + 27 - dx * dx / 90;
        uint32_t h = scatter((uint32_t)i + 5u);
        box(cx + dx, y - (int32_t)(h & 7u), 2, 2 + (int32_t)(h & 7u), 0x140a08);
        if ((h >> 8 & 3u) != (v->ms / 500u & 3u)) box(cx + dx, y - (int32_t)(h >> 3 & 7u), 1, 1, 0xffc070);
    }
    for (uint32_t i = 0; i < 6u; i++) {
        uint32_t age = v->ms - spark[i].born;
        if (!spark[i].live || age > 1300u) continue;
        int32_t x = cx - 26 + spark[i].place % 53, a = (int32_t)age;
        glow(x, cy + 20 - a / 70, 7 + a / 90, 0xff7a1c, 256 - a / 6);
        glow(x, cy + 21 - a / 80, 4 + a / 200, 0xfff0b0, 230 - a / 5);
    }
    glow(cx - 15, cy - 17, 8, 0xffffff, 256);
    glow(cx - 15, cy - 17, 4, 0xffffff, 256);
    glow(cx + 19, cy + 6, 5, 0x9fd8ff, 120);
    glow(cx, cy, pupil + 12, 0xff4a10, shine - 60);
}

/* ---- 3. RAIN GLASS: a neon street. Each note strikes one of the signs. */
static void sign(int32_t x, int32_t y, uint32_t seed, Col c)
{
    uint32_t h = scatter(seed * 97u + 3u);              /* invented characters, made of strokes */
    if (y > top + STRIP || y + 15 < top) return;
    if (h & 1u) box(x + 1, y + 1, 12, 2, c);
    if (h & 2u) box(x, y + 6, 14, 2, c);
    if (h & 4u) box(x + 2, y + 11, 10, 2, c);
    if (h & 8u) box(x + 2, y + 1, 2, 12, c);
    if (h & 16u) box(x + 6, y, 2, 13, c);
    if (h & 32u) box(x + 10, y + 3, 2, 10, c);
    if (!(h & 56u)) box(x + 6, y, 2, 13, c);
    if (h & 64u) for (int32_t i = 0; i < 6; i++) box(x + 7 + i, y + 7 + i, 2, 1, c);
    if (h & 128u) for (int32_t i = 0; i < 6; i++) box(x + 6 - i, y + 7 + i, 2, 1, c);
}

static int32_t walk_right(uint32_t ms) { return (int32_t)(ms / 30u % 330u) - 40; }
static int32_t walk_left(uint32_t ms) { return 270 - (int32_t)((ms + 5000u) / 41u % 360u); }

static void walker(int32_t x, uint32_t ms, Col tube)
{
    int32_t step = turn(ms * 4u) / 70, foot = 126;
    glow(x + 4, foot - 26, 15, tube, 120);
    box(x - 3, foot - 21, 7, 14, 0x060408);            /* coat, head, legs */
    box(x - 2, foot - 26, 5, 5, 0x060408);
    box(x - 2 + step / 2, foot - 8, 2, 8, 0x060408);
    box(x + 1 - step / 2, foot - 8, 2, 8, 0x060408);
    box(x + 4, foot - 36, 2, 21, mix(tube, 0xffffff, 170));
    for (int32_t i = 0; i < 6; i++) {                  /* the umbrella */
        int32_t half = root(196 - (5 - i) * (5 - i) * 7);
        box(x + 5 - half, foot - 41 + i, 2 * half, 1, mix(0x141826, tube, i == 5 ? 150 : 24 + i * 6));
    }
    for (int32_t y = foot; y < foot + 16; y += 2)      /* its light on the wet street */
        box(x + 4 + turn(ms * 3u + (uint32_t)y * 300u) / 120, y, 3, 1, mix(0x101018, tube, 150 - (y - foot) * 8));
}

static void scene_street(const View *v)
{
    static const Col NEON[4] = {0xff2c78, 0x20e0ff, 0xffa020, 0x9a50ff};
    static const uint8_t PLACE[4] = {16, 60, 164, 208};
    sky(0x06050e, 0x181024, 0x0a0a14, 104);
    for (uint32_t i = 0; i < 8u; i++) {                /* lights out of focus, far down the street */
        uint32_t h = scatter(i + 400u);
        glow(84 + (int32_t)(h % 74u) + turn(v->ms / 5u + h) / 60, 58 + (int32_t)(h >> 8 & 31u),
             5 + (int32_t)(h >> 16 & 7u), NEON[h >> 24 & 3u], 90 + turn(v->ms / 2u + h) / 6);
    }
    box(0, 0, 50, 106, 0x07070d);
    box(50, 18, 30, 88, 0x0b0a14);
    box(158, 8, 28, 98, 0x0b0a14);
    box(186, 0, 54, 106, 0x07070d);
    for (uint32_t k = 0; k < 4u; k++) {
        int32_t x = PLACE[k], power = 120 + turn(v->ms + k * 1300u) / 16;
        if (scatter(v->ms / 60u + k * 50u) % 23u == 0u) power = 40;                 /* a bad tube */
        for (uint32_t i = 0; i < 6u; i++) {
            uint32_t age = v->ms - spark[i].born;
            if (spark[i].live && age < 900u && (spark[i].place & 3u) == k)
                power = power > 256 - (int32_t)age / 7 ? power : 256 - (int32_t)age / 7;
        }
        int32_t y0 = 10 + (int32_t)(k * 7u % 12u);
        Col c = mix(mix(0x0c0a14, NEON[k], power), 0xffffff, power - 190);
        glow(x + 7, y0 + 34, 44, NEON[k], power * 3 / 8);
        box(x - 3, y0 - 3, 20, 1, c);
        box(x - 3, y0 + 74, 20, 1, c);
        for (uint32_t g = 0; g < 4u; g++)
            sign(x, y0 + 2 + (int32_t)g * 18, k * 8u + g + (k == 1u ? v->ms / 2600u * 40u : 0u), c);
        for (int32_t y = top < 106 ? 106 : top; y < top + STRIP; y++) {            /* wet asphalt */
            int32_t shift = turn(v->ms * 2u + (uint32_t)(y * y * 14)) * (y - 100) / 900;
            if (turn(v->ms + (uint32_t)y * 1500u) < -110) continue;
            for (int32_t i = clampi(x + shift - 2, 0, W); i < clampi(x + shift + 16, 0, W); i++)
                add(at(i, y), NEON[k], (uint32_t)(power * (150 - y) / 90), DITHER[y & 3][i & 3]);
        }
    }
    walker(walk_right(v->ms), v->ms, 0xbfe8ff);
    walker(walk_left(v->ms), v->ms + 300u, 0xffd0a0);
    rain(v->ms, 54, -14, 0xa8c0e8, 130);
    rain(v->ms * 5u / 4u + 7000u, v->level / 4u, -16, 0xc0d4f4, 60u + v->level / 2u);      /* playing brings it down */
}

/* ---- At power-on: two pyramids of light at the end of the day. */
static void pyramid(int32_t cx, int32_t apex, int32_t base, int32_t cap, int32_t slope, Col body, Col haze,
                    uint32_t ms, uint32_t density)
{
    for (int32_t y = apex < top ? top : apex; y < base && y < top + STRIP; y++) {
        int32_t step = (y - apex) / 5 * 5, half = cap + step * slope / 256;
        int32_t x = cx - half < 0 ? 0 : cx - half, end = cx + half < W ? cx + half : W;
        Col c = mix(body, haze, (y - apex) * 200 / (base - apex));
        const uint8_t *d = DITHER[y & 3];
        uint16_t *p = at(x, y);
        for (; x < end; x++, p++) {
            int32_t across = x - cx;
            Col one = across > 0 ? mix(c, haze, 60) : c;                             /* the lit side */
            if ((across & 7) == 0 || (y - apex) % 5 == 0) one = mix(one, 0x080406, 90);
            else if ((x & 1) && (y & 1)) {
                uint32_t h = scatter((uint32_t)(x * 733 + y * 41));
                if ((h & 255u) < density) one = (h >> 8 & 31u) == ms / 400u % 32u ? 0x402010 : 0xffd488;
            }
            *p = pack(one, d[x & 3]);
        }
    }
    for (int32_t k = 0; k < 5; k++) {                  /* lifts on the outside of the wall */
        int32_t y = base - ((int32_t)(ms / 24u) + k * 23) % (base - apex);
        glow(cx - 3, y, 3, 0xffffff, 230);
        glow(cx + 4, apex + base - y, 3, 0xffa050, 200);
    }
}

/* The 27 keys of the panel, from F: 16 white ones, 15 pixels each. */
static void keyboard(const View *v, int32_t y, int32_t tall, int32_t black, Col white, Col on, Col kept, Col shine)
{
    static const uint8_t WHITE[7] = {0, 2, 4, 5, 7, 9, 11}, BLACK[7] = {1, 3, 0, 6, 8, 10, 0};
    for (int32_t i = 0; i < 16; i++) {
        int32_t key = WHITE[(i + 3) % 7] + 12 * ((i + 3) / 7) - 5;
        uint32_t down = v->keys >> key & 1u, held = v->chord >> key & 1u;
        box(i * 15, y, 14, tall, down ? on : held ? kept : white);
        box(i * 15 + 14, y, 1, tall, 0x06050a);
        if (down) glow(i * 15 + 7, y + 4, 22, shine, 190);
    }
    for (int32_t i = 0; i < 15; i++) {
        int32_t note = BLACK[(i + 3) % 7], key = note + 12 * ((i + 3) / 7) - 5;
        if (!note) continue;
        uint32_t down = v->keys >> key & 1u, held = v->chord >> key & 1u;
        box(i * 15 + 10, y, 9, black, down ? mix(on, shine, 160) : held ? mix(kept, 0, 60) : 0x06060c);
        if (down) glow(i * 15 + 14, y + 2, 18, shine, 170);
    }
}

/* An old piano with photographs on it, a green lamp and a metronome that keeps the pulse. */
static void photo(int32_t x, int32_t y, uint32_t which, int32_t lit)
{
    Col paper = mix(0x343c30, 0xe8e4c8, lit), dark = mix(0x0c100c, 0x2c2c20, lit), pale = mix(0x283024, 0xb8b48c, lit);
    Col grey = mix(0x181c18, 0x707458, lit);
    box(x + 2, y + 2, 36, 32, 0x030503);
    box(x, y, 36, 32, paper);
    box(x + 2, y + 2, 32, 26, grey);
    switch (which) {
    case 0:                                            /* somebody at a window */
        box(x + 21, y + 4, 10, 16, pale); box(x + 25, y + 4, 1, 16, grey); box(x + 21, y + 11, 10, 1, grey);
        disc(x + 12, y + 12, 4, dark, H); box(x + 7, y + 10, 3, 9, dark); box(x + 7, y + 17, 11, 11, dark);
        break;
    case 1:                                            /* a house and its tree */
        box(x + 2, y + 2, 32, 16, pale);
        for (int32_t i = 0; i < 8; i++) box(x + 15 - i, y + 7 + i, 2 * i + 1, 1, dark);
        box(x + 9, y + 15, 13, 9, mix(grey, pale, 120)); box(x + 13, y + 18, 3, 6, dark);
        box(x + 28, y + 12, 2, 12, dark); disc(x + 28, y + 10, 4, dark, H); box(x + 2, y + 24, 32, 4, dark);
        break;
    case 2:                                            /* two children and the sea */
        box(x + 2, y + 2, 32, 11, pale); box(x + 2, y + 13, 32, 1, paper);
        box(x + 11, y + 15, 3, 7, dark); disc(x + 12, y + 13, 2, dark, H); box(x + 11, y + 22, 1, 4, dark); box(x + 13, y + 22, 1, 4, dark);
        box(x + 17, y + 17, 3, 6, dark); disc(x + 18, y + 15, 2, dark, H); box(x + 17, y + 23, 1, 3, dark); box(x + 19, y + 23, 1, 3, dark);
        box(x + 14, y + 19, 3, 1, dark);
        break;
    default:                                           /* a room with a round mirror, for the scanner */
        box(x + 2, y + 20, 32, 8, dark); box(x + 4, y + 14, 12, 8, mix(grey, pale, 80)); box(x + 4, y + 11, 2, 11, dark);
        disc(x + 25, y + 10, 6, dark, H); disc(x + 25, y + 10, 5, pale, H);
        box(x + 24, y + 7, 3, 3, dark); box(x + 25, y + 6, 1, 5, dark); box(x + 22, y + 11, 7, 3, dark);      /* somebody */
        box(x + 21, y + 8, 1, 2, paper);
    }
}

static void scene_piano(const View *v)
{
    static const uint8_t AT[4][2] = {{52, 52}, {92, 48}, {131, 53}, {170, 49}};
    enum { LAMP = 206, SHELF = 88, KEYS = 108 };
    int32_t loud = (int32_t)v->level, flicker = turn(v->ms * 7u) / 60 + turn(v->ms / 2u) / 40;
    for (int32_t y = top; y < top + STRIP; y++) row_fill(y, mix(0x0a0e10, 0x182018, y * 2));
    for (int32_t i = 0; i < 8; i++)                    /* wallpaper */
        for (int32_t j = 0; j < 4; j++) glow(15 + i * 30 + (j & 1) * 15, 8 + j * 22, 5, 0x2c4030, 90);
    glow(LAMP, 40, 120, 0x3c8048, 150 + loud / 4 + flicker);
    glow(LAMP - 40, 84, 96, 0xb0a050, 80 + loud / 5 + flicker);

    for (uint32_t i = 0; i < 4u; i++) {                /* a note lights a photograph */
        int32_t lit = 122 + (int32_t)i * 22 + flicker;
        for (uint32_t k = 0; k < 6u; k++) {
            int32_t age = (int32_t)(v->ms - spark[k].born);
            if (spark[k].live && age < 1200 && spark[k].place % 4u == i) lit += (1200 - age) / 11;
        }
        photo(AT[i][0], AT[i][1], i, clampi(lit, 0, 256));
    }
    int32_t swing = turn(v->swing) * 11 / 100;         /* the metronome: +-28 */
    for (int32_t y = 40; y < SHELF; y++) box(26 - (y - 34) / 5, y, 2 * (y - 34) / 5 + 1, 1, mix(0x241410, 0x4c2c1c, y * 2));
    for (int32_t i = 0; i < 38; i++) box(26 + swing * i / 38, 82 - i + (swing < 0 ? -swing : swing) * i / 260, 1, 2, 0xc8b480);
    box(24 + swing * 24 / 38, 56, 5, 5, 0xe8d090);
    box(16, SHELF - 4, 21, 4, 0x140c0a);

    box(LAMP - 1, 44, 3, SHELF - 46, 0x8c7434);        /* the lamp */
    box(LAMP - 13, SHELF - 4, 27, 4, 0x6c5828); box(LAMP - 13, SHELF - 4, 27, 1, 0xd0b060);
    for (int32_t j = 0; j < 17; j++) {
        int32_t half = 13 + root(j * 34);
        for (int32_t y = 26 + j; y >= top && y < top + STRIP; y = H * 2)
            for (int32_t x = -half; x <= half; x++)
                if (LAMP + x < W) *at(LAMP + x, y) = pack(mix(0x1c7848, 0x90f0a0, 150 - (x + 8 < 0 ? -x - 8 : x + 8) * 7 + j * 4 + flicker), DITHER[y & 3][(LAMP + x) & 3]);
    }
    box(LAMP - 28, 43, 57, 2, 0xf8f4c0);
    glow(LAMP, 45, 34, 0xf0e890, 150 + flicker);

    box(0, SHELF, W, 3, mix(0x6c4428, 0xb88450, loud / 2));        /* the piano */
    box(0, SHELF + 3, W, KEYS - SHELF - 3, 0x241410);
    for (int32_t i = 0; i < W; i += 4) {
        int32_t grain = turn((uint32_t)i * 37u) / 40;
        box(i, SHELF + 8 + (grain & 3), 4, 1, 0x34201a);
    }
    glow(LAMP - 20, SHELF + 4, 70, 0x9c7838, 120 + flicker);
    glow(120, SHELF + 11, 9, 0xd8b060, 90);                        /* the maker's name, worn off */
    keyboard(v, KEYS, 36, 21, 0x98987c, 0x78e0a0, 0x5c8c68, 0x60ff98);

    for (uint32_t i = 0; i < 56u; i++) {               /* dust in the light; playing stirs it */
        uint32_t h = scatter(i + 3000u);
        int32_t x = (int32_t)(((h & 255u) + v->ms / (150u + (h >> 8 & 127u))) % W) + turn(v->ms / 5u + h) / 24;
        int32_t y = 100 - (int32_t)(((h >> 15 & 127u) + v->ms / (190u + (h >> 22 & 127u))) % 100u) + turn(v->ms / 3u + h * 3u) * (20 + loud / 4) / 1400;
        int32_t near = 200 - (LAMP - 20 - x < 0 ? x - LAMP + 20 : LAMP - 20 - x);
        if (x >= 0 && x < W && y >= top && y < top + STRIP) add(at(x, y), 0xe8e8b0, (uint32_t)clampi(near + turn(v->ms + h) / 6, 0, 210), 0);
    }
    int32_t moth = LAMP + turn(v->ms * 3u / 2u) / 7, my = 22 + turn(v->ms * 5u / 2u + 700u) / 18;
    box(moth - 1 - (v->ms / 60u & 1u ? 1 : 0), my, 3 + (v->ms / 60u & 1u ? 2 : 0), 1, 0xe8e0c0);
}

/* A temple under a red planet, fires between its columns, and somebody at a great drum. */
static void bolt(int32_t x, uint32_t seed, int32_t power)
{
    for (int32_t y = 0; y < 104; y += 6) {
        int32_t next = x + (int32_t)(scatter(seed + (uint32_t)y) % 19u) - 9;
        if (y + 6 >= top && y < top + STRIP) {
            for (int32_t i = 0; i < 6; i++) glow(x + (next - x) * i / 6, y + i, 7, 0x90a8ff, power / 4);
            limb(x, y, next, y + 6, power > 150 ? 2 : 1, mix(0x8090e0, 0xffffff, power));
            if (scatter(seed * 3u + (uint32_t)y) % 4u == 0u)                      /* it forks */
                limb(next, y + 6, next + (int32_t)(scatter(seed + (uint32_t)y * 7u) % 41u) - 20, y + 20, 1, mix(0x404878, 0xc0d0ff, power));
        }
        x = next;
    }
}

static void scene_temple(const View *v)
{
    static const uint8_t COLUMN[7][2] = {{84, 50}, {106, 50}, {128, 50}, {150, 50}, {172, 50}, {194, 50}, {222, 70}};
    enum { FLOOR = 106 };
    int32_t loud = (int32_t)v->level, cold = v->flash;
    sky(0x0a0818, 0x4c1c38, 0xc8603c, 92);
    for (uint32_t i = 0; i < 50u; i++) {
        uint32_t h = scatter(i + 8000u);
        int32_t x = (int32_t)(h % W), y = (int32_t)(h >> 9 & 63u);
        if (y >= top && y < top + STRIP) add(at(x, y), 0xffe0e0, 60u + (h >> 20 & 127u), 0);
    }
    glow(46, 40, 70, 0xa03c28, 110 + loud / 4);
    for (int32_t y = 8 < top ? top : 8; y < 73 && y < top + STRIP; y++) {          /* the planet turns */
        int32_t dy = y - 40, half = root(1024 - dy * dy);
        const uint8_t *d = DITHER[y & 3];
        for (int32_t x = -half; x <= half; x++) {
            int32_t land = turn((uint32_t)((x + (x * x * x >> 11)) * 46 + dy * 21) + v->ms / 9u) + turn((uint32_t)(x * 90 - dy * 70) + v->ms / 6u) / 2;
            int32_t light = clampi(190 - x * 5 - dy * 2 - (x * x + dy * dy) / 16, 20, 256);
            Col c = dy < -26 + turn((uint32_t)x * 200u) / 120 ? 0xf0dcd0 : mix(0xd06838, 0x743020, 128 + land / 2);
            *at(46 + x, y) = pack(mix(0x180810, c, light), d[(46 + x) & 3]);
        }
    }
    for (int32_t i = 0; i < 6; i++) {                  /* clouds gather */
        uint32_t h = scatter((uint32_t)i + 640u);
        int32_t x = (int32_t)(((h & 511u) + v->ms / (50u + (h >> 9 & 31u))) % 420u) - 90, y = 6 + i * 12;
        for (int32_t j = 0; j < 9; j++) {
            int32_t half = 34 + (int32_t)(h >> 16 & 31u) - (j - 4) * (j - 4) * 2 + turn((uint32_t)(j * 900 + i * 500) + v->ms / 8u) / 60;
            box(x - half, y + j, 2 * half, 1, mix(mix(0x140c1c, 0x7c3838, j * 16 + i * 8), 0xc0ccff, cold * (9 - j) / 14));
        }
    }
    if (cold > 40) bolt(v->strike ? 6 + v->strike * 8 : 120 + v->bolt * 71 % 110, v->bolt * 977u, cold);
    for (int32_t x = 0; x < W; x++) {                  /* hills */
        int32_t y = 98 - turn((uint32_t)x * 22u + 300u) / 42 - turn((uint32_t)x * 61u) / 90;
        box(x, y, 1, H + 24 - y, mix(0x1c0c18, 0x586088, cold / 2));
    }
    box(70, FLOOR, 170, 3, mix(0x5c3830, 0xc0c8f0, cold / 2)); box(64, FLOOR + 3, 176, 4, mix(0x3c2428, 0x9098c0, cold / 2));
    box(58, FLOOR + 7, 182, 40, mix(0x20141c, 0x404868, cold / 2));
    for (int32_t i = 0; i < 6; i++) {                  /* a fire between each pair; a note feeds one */
        int32_t x = 100 + i * 22, feed = 0;
        for (uint32_t k = 0; k < 6u; k++) {
            int32_t age = (int32_t)(v->ms - spark[k].born);
            if (spark[k].live && age < 1300 && spark[k].place % 6u == (uint32_t)i) feed = feed > 1300 - age ? feed : 1300 - age;
        }
        int32_t tall = 5 + loud / 40 + feed / 90, lick = turn(v->ms * 11u + (uint32_t)i * 1300u) / 90;
        glow(x, FLOOR - 6, 26 + feed / 50, 0xff6a20, 120 + feed / 10 + lick * 8);
        glow(x + lick / 2, FLOOR - 4 - tall / 2, tall, 0xffa030, 230);
        glow(x, FLOOR - 3, tall / 2 + 2, 0xfff0b0, 230);
    }
    for (int32_t i = 0; i < 7; i++) {
        int32_t x = COLUMN[i][0], y = COLUMN[i][1];
        for (int32_t k = 0; k < 11; k++) {             /* fluted; warm from the fires, cold from the sky */
            int32_t round = k < 5 ? k : 10 - k, groove = k & 1 ? 40 : 0;
            Col c = mix(0x2c1820, 0xd88858, clampi(30 + round * 24 - groove + loud / 5, 0, 256));
            box(x + k, y + 5, 1, FLOOR - y - 5, mix(c, 0xc8d4ff, cold * (round + 2) / 10));
        }
        if (i == 6) { box(x + 1, y + 2, 7, 4, 0x442830); continue; }                /* this one broke */
        box(x - 2, y + 2, 15, 4, mix(0x74483c, 0xd0d8ff, cold / 2));
    }
    box(80, 42, 130, 10, mix(0x4c2c30, 0xb0b8e8, cold / 2)); box(80, 42, 130, 1, mix(0x94604c, 0xf0f4ff, cold));
    for (int32_t i = 0; i < 13; i++) box(84 + i * 10, 45, 4, 5, mix(0x301c24, 0x7078a0, cold / 2));
    for (int32_t j = 0; j < 14; j++) box(80 + j * 5, 41 - j, clampi(116 - j * 9, 0, 130), 1, mix(0x40242c, 0xa0a8d8, cold / 2));

    uint32_t since = v->ms - spark[(spark_next + 5u) % 6u].born;                    /* the drummer */
    int32_t rolling = v->touch > 15, hit = since < 260u ? (int32_t)since / 26 : 10;
    enum { DX = 40, DY = 118 };
    Col dark = mix(0x0c060c, 0x283050, cold / 2);
    for (int32_t k = 0; k < 2; k++) {
        int32_t up = rolling ? 5 + turn(v->ms * 34u + (uint32_t)k * 2048u) / 52 : (spark_next & 1u) == (uint32_t)k ? hit : 10;
        int32_t hx = DX - 14 + k * 28, hy = DY - 9 - up;
        limb(DX - 5 + k * 10, DY - 22, DX - 13 + k * 26, DY - 14 - up / 2, 3, dark);
        limb(DX - 13 + k * 26, DY - 14 - up / 2, hx + (k ? -5 : 5), hy, 2, dark);
        disc(hx + (k ? -6 : 6), hy, 2, 0xd8b898, H + 24);
    }
    box(DX - 6, DY - 24, 14, 20, dark); disc(DX + 1, DY - 30, 5, dark, H + 24);
    int32_t shake = since < 400u ? turn(v->ms * 60u) * (400 - (int32_t)since) / 80000 : 0;
    for (int32_t j = 0; j < 22; j++) {
        int32_t half = 24 - j * j / 26;
        box(DX - half, DY - 4 + j, 2 * half, 1, mix(0x7c3c1c, 0x20101c, j * 11));
        box(DX - half + 6, DY - 4 + j, 3, 1, mix(0xe89850, 0x301820, j * 11));
    }
    box(DX - 25, DY - 6 + shake, 50, 3, mix(0xe8d0b0, 0xffffff, cold / 2));
    glow(DX, DY - 4, 34, 0xff9040, since < 500u ? (500 - (int32_t)since) / 3 : 0);
}

static void scene_pyramids(const View *v)
{
    int32_t loud = (int32_t)v->level;
    sky(0x1c0c10, mix(0x8c3c14, 0xb85418, loud), 0xf8a848, 70);
    int32_t sun = 82 + turn(v->ms / 40u) / 40;
    glow(158, sun, 78 + v->touch / 5, 0xff9a30, 120 + loud / 3 + v->touch / 2);
    disc(158, sun, 21 + loud / 40 + v->touch / 14, 0xffe8b0, H);
    for (int32_t y = top; y < top + STRIP; y++) {      /* smog drifts across the sun */
        int32_t t = turn((uint32_t)(y * 170) + v->ms / 6u) + turn((uint32_t)(y * 67) - v->ms / 9u);
        if (y < 40 || t < 120) continue;
        const uint8_t *d = DITHER[y & 3];
        uint16_t *p = at(0, y);
        for (int32_t x = 100; x < 216; x++) if (d[x & 3] < (t - 100) / 60 - (x < 158 ? 158 - x : x - 158) / 9) p[x] = pack(0xc06a24, d[x & 3]);
    }
    pyramid(214, 66, 132, 8, 210, 0x5c2c18, 0xc87430, v->ms, 60);
    flyer(280 - (int32_t)(v->ms / 21u % 520u), 44 + turn(v->ms / 3u) / 40, -1, v->ms, 1);
    for (int32_t i = 0; i < 3; i++)
        beam(78 + i * 8, 34, -4, turn(v->ms / 4u + (uint32_t)i * 1100u) * 3 / 4, 50, 0xffe8c0, 110 + loud / 3);
    pyramid(86, 34, 134, 14, 208, 0x1a0c0c, 0x7c3c1a, v->ms, 74);
    for (uint32_t i = 0; i < 6u; i++) {                /* every note sends a lift up the edge */
        int32_t age = (int32_t)(v->ms - spark[i].born), y = 131 - age / 26, half = 7 + (y - 34) * 208 / 256;
        if (!spark[i].live || age > 2500) continue;
        int32_t x = 86 + (spark[i].place & 1u ? half : -half);
        glow(x, y, 11, 0xffb060, age > 2100 ? (2500 - age) / 2 : 230);
        box(x - 1, y - 2, 3, 4, 0xfff4e0);
    }
    box(0, 132, W, 12, 0x0a0606);
    for (int32_t i = 0; i < 12; i++) {                 /* the landing deck runs its lights */
        int32_t on = (int32_t)(v->ms / 110u) % 12 == i;
        glow(10 + i * 20, 137, on ? 8 : 3, on ? 0xfff0d0 : 0xff7030, on ? 256 : 170);
    }
}

/* ---- 4. SILK STRINGS: the sun over open water. Every sound has its own time of day. */
typedef struct { Col sky, glow, sea, sun; } Day;
static Day blend_day(const Day *a, const Day *b, int32_t t)
{
    return (Day){mix(a->sky, b->sky, t), mix(a->glow, b->glow, t), mix(a->sea, b->sea, t), mix(a->sun, b->sun, t)};
}

/* v->dusk runs from 0, a low sun, over the last light and the stars to 1024, a risen moon. The
 * root of the kept chord tints the air; neighbours on the circle of fifths have related colours. */
static void scene_sunset(const View *v)
{
    static const Day DAYS[PATCHES] = {
        {0x221c4e, 0xff8e2e, 0x0c1e42, 0xffde86},      /* late sun */
        {0x3a1228, 0xe85222, 0x240e1e, 0xffaa54},      /* copper */
        {0x1c5c8c, 0xbeecf4, 0x084668, 0xfffff6},      /* clear noon */
        {0x3a2c70, 0xffa088, 0x1c2858, 0xffecd0},      /* dawn */
        {0x181042, 0x9660c4, 0x14103e, 0xecd0ff},      /* violet dusk */
        {0x181c40, 0x6078b8, 0x0c1c3c, 0xffe0d0},      /* a cold evening */
        {0x1c3838, 0xd8b088, 0x103034, 0xfff0d0},      /* green air */
        {0x2c1c44, 0xe07858, 0x1c1838, 0xffd8b0},      /* before the storm */
        {0x4c2418, 0xffa070, 0x2c2030, 0xffe0b8},      /* dust in the air */
        {0x0e2c48, 0x88e0d0, 0x0a2c40, 0xf0fff8},      /* the far north */
        {0x182448, 0xff9a78, 0x182040, 0xffe0c8},      /* landfall */
        {0x161028, 0xa088e0, 0x120e2c, 0xf0e0ff},      /* another world */
    };
    static const Col TINT[6][2] = {{0x3a2c70, 0xffa088}, {0x4c2460, 0xff7890}, {0x34206c, 0xd070c8},
                                  {0x24307c, 0x9c88f0}, {0x204c78, 0xa8c8e8}, {0x442444, 0xff8060}};
    static Day from, to, now;
    static uint32_t moved_at, tint = 999;
    enum { HORIZON = 82 };
    if (!top || tint == 999) {
        uint32_t want = (uint32_t)v->sound * 16u + v->root;
        if (want != tint) {                            /* the sky takes three seconds to follow a new chord */
            to = DAYS[v->sound];
            if (v->root < 12u) {
                const Col *air = TINT[v->root * 7u % 12u / 2u];
                to.sky = mix(to.sky, air[0], 170);
                to.glow = mix(to.glow, air[1], 170);
            }
            from = tint == 999 || v->since < 200u ? to : now;
            tint = want;
            moved_at = v->ms;
        }
        now = blend_day(&from, &to, clampi((int32_t)((v->ms - moved_at) / 12u), 0, 256));
    }
    int32_t dusk = v->dusk, loud = (int32_t)v->level;
    int32_t sunk = clampi(dusk * 256 / 560, 0, 256), night = clampi((dusk - 400) * 256 / 420, 0, 256);
    int32_t risen = clampi((dusk - 690) * 256 / 334, 0, 256), red = clampi(dusk * 256 / 480, 0, 256);
    Day day = {mix(now.sky, 0x141034, red * 3 / 5), mix(now.glow, 0xd83c34, red * 3 / 5),
               mix(now.sea, 0x101634, red / 2), mix(now.sun, 0xff7038, red * 4 / 5)};
    static const Day DARK = {0x060716, 0x182c50, 0x060c1c, 0xff7038};
    day = blend_day(&day, &DARK, night);
    int32_t radius = 27 + loud / 14, height = HORIZON - 12 + sunk * 60 / 256 + turn(v->ms / 30u) / 50;
    int32_t moon_x = 172 - risen * 26 / 256, moon_y = 100 - risen * 68 / 256, warm = 256 - sunk;
    for (int32_t y = top; y < top + STRIP; y++) {
        const uint8_t *d = DITHER[y & 3];
        if (y < HORIZON) {
            row_fill(y, mix(day.sky, day.glow, y * y / (HORIZON * HORIZON / 256) * (160 + loud / 2) >> 8));
            continue;
        }
        int32_t deep = y - HORIZON;
        int32_t swell = turn(v->ms / 2u + (uint32_t)(deep * deep * 6)) * (deep + 6) / 200;
        row_fill(y, mix(day.sea, day.glow, clampi(80 - deep * 3 / 2 + swell, 0, 150)));
        /* The light on the water: broken rows that widen towards the player. */
        int32_t ripple = turn(v->ms * 2u + (uint32_t)(deep * 1130)) + turn(v->ms * 3u - (uint32_t)(deep * 710));
        int32_t half = clampi(9 + deep * 2 / 3 + loud / 12 + ripple * (deep + 10) / 420, 0, 118);
        if (ripple < -170) continue;
        uint16_t *p = at(0, y);
        int32_t wide = half * (64 + warm * 3 / 4) >> 8;
        if (warm > 8)
            for (int32_t x = 120 - wide; x < 120 + wide; x++)
                blend(p + x, mix(day.glow, day.sun, 110 + loud / 2 - (x < 120 ? 120 - x : x - 120)), clampi(warm * 3, 0, 256));
        wide = half * 5 / 8;
        if (risen > 40)
            for (int32_t x = moon_x - wide < 0 ? 0 : moon_x - wide; x < moon_x + wide && x < W; x++)
                add(p + x, 0xa8bce0, (uint32_t)(risen * (90 + loud / 3) >> 8), d[x & 3]);
    }
    if (top >= HORIZON) return;
    if (night > 30) {
        for (uint32_t i = 0; i < 80u; i++) {
            uint32_t h = scatter(i + 900u);
            int32_t x = (int32_t)(h % W), y = (int32_t)(h >> 9 & 127u) * 76 / 128;
            int32_t bright = (int32_t)(80u + (h >> 17 & 63u)) + turn(v->ms * 2u + h) / 3;
            if (y >= top && y < top + STRIP) add(at(x, y), 0xdce6ff, (uint32_t)(clampi(bright, 10, 256) * night >> 8), 0);
        }
        for (uint32_t i = 0; i < 6u; i++) {            /* a note lets a star fall */
            uint32_t age = v->ms - spark[i].born, h = scatter(spark[i].born);
            if (!spark[i].live || age > 620u) continue;
            int32_t x = 30 + (int32_t)(h % 180u) + (int32_t)age / 9, y = 6 + (int32_t)(h >> 9 & 31u) + (int32_t)age / 22;
            for (int32_t k = 0; k < 22; k++)
                if (y - k * 9 / 22 >= top && y - k * 9 / 22 < top + STRIP && x - k >= 0 && x - k < W)
                    add(at(x - k, y - k * 9 / 22), 0xffffff, (uint32_t)((22 - k) * (620 - (int32_t)age) / 60 * night >> 8), 0);
        }
    }
    if (sunk < 256) {
        glow(120, height, radius * 3, day.glow, (130 + loud / 4) * warm >> 8);
        disc(120, height, radius, day.sun, HORIZON);
        for (int32_t i = 0; i < 5; i++)                /* bars of haze across the lower half */
        {
            int32_t y = 69 + i * 6, half = root(clampi(radius * radius - (y - height) * (y - height), 0, 65535));
            if (y < HORIZON - 3 && half) box(120 - half, y, 2 * half + 1, 1 + i / 2, mix(day.sky, day.glow, 170 + i * 12));
        }
    }
    if (risen) {
        glow(moon_x, moon_y, 46, 0x6880b8, (90 + loud / 2) * risen >> 8);
        disc(moon_x, moon_y, 14, mix(0xf0b888, 0xecf0f8, risen), HORIZON);
        disc(moon_x - 4, moon_y - 3, 3, mix(0xd09c78, 0xc8d0e0, risen), HORIZON);
        disc(moon_x + 4, moon_y + 4, 2, mix(0xd09c78, 0xccd4e4, risen), HORIZON);
    }
    if (night < 120)
        for (uint32_t i = 0; i < 7u; i++) {            /* gulls, far off */
            int32_t x = (int32_t)((v->ms / 60u + i * 13u) % 330u) - 40, y = 26 + (int32_t)(i * 5u % 14u) + turn(v->ms / 3u + i * 600u) / 90;
            int32_t flap = turn(v->ms * 5u + i * 900u) / 128;
            Col c = mix(day.sky, 0, 150);
            box(x - 3, y - flap, 3, 1, c); box(x, y, 1, 1, c); box(x + 1, y - flap, 3, 1, c);
        }
}

/* ---- 5. GHOST CHOIR: a roof in the rain. Each note lets a dove go. */
static void dove(int32_t x, int32_t y, uint32_t ms, int32_t fade)
{
    int32_t flap = turn(ms * 11u);
    Col c = mix(0x20384c, 0xf4f8ff, fade);
    glow(x, y, 17, 0x7098c0, fade / 3);
    for (int32_t i = 1; i < 14; i++) {                 /* wings: raised at the wrist, then trailing */
        int32_t lift = i < 6 ? i * flap / 180 : 6 * flap / 180 + (i - 6) * (flap - 110) / 300;
        int32_t deep = i < 8 ? 5 : i < 11 ? 4 : 2;
        box(x + i, y - lift, 1, deep, c);
        box(x - i, y - lift, 1, deep, c);
    }
    box(x - 1, y - 4, 3, 10, c);
    box(x - 3, y + 6, 7, 3, mix(c, 0x20384c, 90));
    box(x, y - 6, 2, 2, c);
}

static void scene_roof(const View *v)
{
    int32_t flash = scatter(v->ms / 90u) % 61u == 0u ? 90 : 0;
    sky(mix(0x02050c, 0x6080a0, flash), mix(0x0a1c2c, 0x7090b0, flash), 0x18384c, 100);
    for (uint32_t i = 0; i < 3u; i++)                  /* searchlights from the streets */
        beam(30 + (int32_t)i * 88, 128, -30, turn(v->ms / 5u + i * 1500u) / 2, 44, 0x90c0e0,
             84 + (int32_t)(v->level >> 2));
    rain(v->ms, 34, 22, 0x7898b8, 90);
    for (uint32_t i = 0; i < 6u; i++) {
        uint32_t age = v->ms - spark[i].born;
        if (!spark[i].live || age > 4200u) continue;
        int32_t a = (int32_t)age, x = 34 + spark[i].place * 171 / 128 % 172;
        dove(x + turn(age * 2u + i * 700u) / 14 + (int32_t)(i & 1u ? a : -a) / 90, 116 - a / 32,
             v->ms + i * 170u, clampi(a / 2, 0, 256));
    }
    box(0, 122, W, 22, 0x03060a);
    box(12, 104, 34, 20, 0x03060a);
    box(176, 96, 46, 28, 0x03060a);
    box(120, 112, 3, 12, 0x03060a);
    glow(121, 110, 7, 0xff2018, v->ms / 600u & 1u ? 230 : 30);
    for (int32_t k = 0; k < 2; k++) {                  /* the vents turn behind their grilles */
        int32_t cx = k ? 199 : 29, cy = k ? 111 : 114, r = k ? 11 : 7;
        disc(cx, cy, r, 0x1c4054, H);
        for (uint32_t b = 0; b < 4u; b++) {
            uint32_t a = v->ms * (k ? 3u : 5u) + b * 1024u;
            for (int32_t i = 0; i < r; i++) box(cx + turn(a) * i / 256 - 1, cy + turn(a + 1024u) * i / 256 - 1, 3, 2, 0x060a10);
        }
    }
    for (uint32_t i = 0; i < 26u; i++) {               /* drops break on the ledge */
        uint32_t h = scatter(i + v->ms / 120u * 31u);
        if ((int32_t)(122u - (h >> 12 & 1u)) >= top && 122 < top + STRIP)
            box((int32_t)(h % W), 121 - (int32_t)(h >> 12 & 1u), 2, 1, 0x7ca0bc);
    }
    rain(v->ms + 900u, 40, 26, 0xb8d4ec, 150);
    rain(v->ms * 5u / 4u + 7000u, v->level / 4u, 30, 0xc8e0f4, 60u + v->level / 2u);
}

/* ---- 6. NIGHT BRASS: blinds, smoke and somebody at the keys. The keys are yours. */
static void scene_room(const View *v)
{
    int32_t sweep = 128 + turn(v->ms / 4u) * 130 / 256;
    for (int32_t y = top; y < top + STRIP; y++) {
        uint16_t *p = at(0, y);
        const uint8_t *d = DITHER[y & 3];
        for (int32_t x = 0; x < W; x += 2) {
            int32_t away = x - sweep + (y - 60) / 2, lit = 170 - (away < 0 ? -away : away) * 2;
            int32_t slat = (y * 2 + x / 5) & 15, smoke = turn((uint32_t)(x * 19 + y * 31) + v->ms / 3u)
                           + turn((uint32_t)(x * 11 - y * 47) - v->ms / 4u);
            lit = clampi(lit, 14, 170) + (int32_t)(v->level >> 2);
            lit = slat < 9 ? lit + smoke / 9 : lit / 5 + smoke / 16;
            Col c = mix(0x06070e, 0x8cb8e0, lit);
            p[x] = pack(c, d[x & 3]);
            p[x + 1] = pack(c, d[(x + 1) & 3]);
        }
    }
    uint32_t spin = v->ms * 2u;                        /* the fan on the ceiling */
    box(181, 0, 3, 16, 0x020306);
    for (uint32_t b = 0; b < 4u; b++) {
        int32_t dx = turn(spin + b * 1024u), dy = turn(spin + b * 1024u + 1024u);
        for (int32_t i = 6; i < 62; i++) box(182 + dx * i / 256, 17 + dy * i / 1100, 3, 3, 0x020306);
    }
    disc(182, 17, 6, 0x020306, H);
    int32_t sway = turn(v->ms / 2u) / 90, nod = (int32_t)(v->level >> 6);          /* the player */
    int32_t cx = 82 + sway;
    for (int32_t y = 72; y < 116; y++) {
        int32_t half = y < 84 ? 9 + (y - 72) * 7 / 4 : 30 + (y - 84) / 4;
        box(cx - half, y, 2 * half, 1, 0x020308);
    }
    disc(cx, 58 + nod, 13, 0x020308, H);
    disc(cx, 67 + nod, 9, 0x020308, H);
    disc(cx - 8, 64 + nod, 7, 0x020308, H);
    disc(cx + 8, 64 + nod, 7, 0x020308, H);
    int32_t rim = 150 - (cx - sweep < 0 ? sweep - cx : cx - sweep);
    for (int32_t i = -9; i < 9; i++)
        glow(cx + 13 - i * i / 14, 58 + nod + i, 2, 0x9cc8f0, rim);
    glow(cx + 40, 97 - (int32_t)(v->ms / 60u % 26u), 6, 0x8098b0, 70);                /* a cigarette */
    glow(cx + 40, 101, 4, 0xff6020, 180 + turn(v->ms * 2u) / 5);

    box(0, 106, W, 14, 0x0c0d14);                      /* the long instrument */
    box(0, 106, W, 1, 0x4c6078);
    box(10, 111, 122, 3, 0x2a1c14);
    glow(12 + (int32_t)(v->touch * 118u / 127u), 112, 7, 0xffa040, v->touch ? 256 : 90);   /* its ribbon */
    for (int32_t i = 0; i < 14; i++) {
        int32_t on = (int32_t)(v->level >> 4) > i;
        box(144 + i * 6, 111, 4, 4, on ? (i > 10 ? 0xff4020 : 0xffb040) : 0x241a18);
    }
    keyboard(v, 120, 24, 14, 0x5c6c84, 0xffc060, 0x9c6434, 0xff9030);
}

/* ---- between the towers. Each column looks along one wall, so the windows keep their
 * perspective without a division for every pixel. */
static void scene_flight(const View *v)
{
    static const Col NEON[4] = {0xff2c78, 0x20d0ff, 0xffa020, 0x60ff90};
    int32_t roll = turn(v->ms / 4u) / 5, drift = turn(v->ms / 6u + 700u) / 9;
    uint32_t ahead = v->ms / 9u;
    Col haze = mix(0x5c2a1c, 0xb8602c, 60 + (int32_t)v->level / 2);
    for (int32_t y = top; y < top + STRIP; y++) row_fill(y, mix(0x0a0c18, haze, y < 84 ? y * 3 : 252 - (y - 84) * 2));
    glow(120 + drift / 3, 80, 60, 0xff9040, 120 + (int32_t)(v->level >> 1));
    for (int32_t x = 0; x < W; x++) {
        int32_t side = x - 120 - drift, right = side > 0;
        if (!right) side = -side;
        if (side < 5) continue;
        int32_t wall = right ? 58 - drift / 3 : 58 + drift / 3, depth = wall * 128 / side;
        uint32_t world = (uint32_t)depth + ahead, block = world >> 6, along = world & 63u;
        uint32_t h = scatter(block * 2u + (uint32_t)right + 31u);
        if (along > 54u) {                              /* a side street: the next wall shows through */
            depth += (int32_t)(64u - along);
            along = 0;
            h = scatter((block + 1u) * 2u + (uint32_t)right + 31u);
        }
        int32_t level = 78 + roll * (x - 120) / 256, tall = 30 + (int32_t)(h & 127u);
        int32_t y0 = level - tall * 128 / depth, y1 = level + 190 * 128 / depth;
        int32_t fog = clampi(depth * 3 / 4 - 14, 0, 236), across = depth * 2;         /* 1/256 of a row */
        Col body = mix(right ? 0x0c0c16 : 0x08080f, haze, fog);
        uint16_t dark[4];
        for (int32_t i = 0; i < 4; i++) dark[i] = pack(along == 0u ? mix(body, haze, 50) : body, DITHER[i][x & 3]);
        int32_t from = y0 < top ? top : y0, to = y1 < top + STRIP ? y1 : top + STRIP;
        uint32_t tube = along - 20u - (h >> 25 & 15u);
        Col neon = mix(NEON[h >> 12 & 3u], haze, fog * 3 / 4);
        uint16_t *p = cv_px + (from - top) * W + x;
        for (int32_t y = from, up = (level - from) * across; y < to; y++, up -= across, p += W) {
            int32_t row = up >> 8;                      /* metres above the car, more or less */
            uint16_t c = dark[y & 3];
            if ((h >> 14 & 1u) && tube < 5u && row > -34 && row < 26) {
                if (((row + 64) & 15) > 3) c = pack(neon, 0);
            } else if ((along & 3u) > 1u && (row & 7) > 3 && depth < 230) {
                uint32_t w = scatter((along >> 2) * 131u + (uint32_t)(row >> 3) * 977u + block * 53u + (uint32_t)right);
                if ((w & 255u) < 74u) c = pack(mix(w >> 9 & 7u ? 0xffc070 : 0x90d8f0, haze, fog), 0);
            }
            *p = c;
        }
    }
    for (uint32_t i = 0; i < 9u; i++) {                /* the traffic below, and what comes the other way */
        uint32_t h = scatter(i + 60u);
        int32_t depth = 300 - (int32_t)((v->ms / (i & 1u ? 5u : 14u) + (h & 1023u)) % 290u);
        int32_t x = 120 + drift + ((int32_t)(h >> 10 & 31u) - 16) * 128 / depth, y = 80 + (30 + (int32_t)(h >> 16 & 31u)) * 128 / depth;
        if (y < H) glow(x, y, 2 + 260 / depth, i & 1u ? 0xe8f4ff : 0xff3818, 256 - depth / 2);
    }
    int32_t x = 120 + drift * 2 / 3 + turn(v->ms / 5u) / 12, y = 88 + turn(v->ms / 7u) / 40;      /* the car ahead */
    glow(x, y + 6, 24, 0x70a8ff, 80);
    box(x - 11, y, 23, 5, 0x07080c);
    box(x - 7, y - 4, 15, 4, 0x10141c);
    box(x - 5, y - 3, 11, 2, 0x304458);
    glow(x - 10, y + 2, 7, 0xff2818, 256);
    glow(x + 10, y + 2, 7, 0xff2818, 256);
    if (v->ms / 110u % 8u < 2u) glow(x + (v->ms / 110u % 8u ? 5 : -5), y - 6, 9, v->ms / 110u % 8u ? 0x4080ff : 0xffffff, 230);
}

/* ---- 10. ICE VOICE: the northern lights gather above every note. */
static int32_t aurora_edge(int32_t x, uint32_t ms, int32_t k)
{
    return 62 - k * 16 + turn((uint32_t)(x * 13 + k * 900) + ms / 4u) / 13 + turn((uint32_t)(x * 41) - ms / 5u) / 34;
}

static int32_t aurora_light(int32_t x, uint32_t ms, int32_t k)
{
    int32_t fold = turn((uint32_t)(x * 97 + k * 700) + ms / 2u) + turn((uint32_t)(x * 211) - ms) / 2;
    return clampi(120 + fold / 4 + turn(ms / 3u + (uint32_t)(x * 9)) / 4, 16, 240);
}

static void scene_aurora(const View *v)
{
    enum { ICE = 100 };
    int32_t loud = (int32_t)v->level / 4;
    uint8_t near[W / 4];
    for (int32_t i = 0; i < W / 4; i++) {              /* a note calls the light to its place */
        int32_t sum = 0;
        for (uint32_t k = 0; k < 6u; k++) {
            int32_t age = (int32_t)(v->ms - spark[k].born), far = i * 4 - across(spark[k].place);
            if (far < 0) far = -far;
            if (spark[k].live && age < 2600 && far < 44) sum += (44 - far) * clampi(age < 200 ? age : (2600 - age) / 12, 0, 200) / 56;
        }
        near[i] = (uint8_t)clampi(sum, 0, 170);
    }
    for (int32_t y = top; y < top + STRIP; y++)
        row_fill(y, y < ICE ? mix(0x060818, 0x0c2c3c, y * 256 / ICE) : mix(0x1c4454, 0x081420, (y - ICE) * 6));
    for (uint32_t i = 0; i < 70u; i++) {
        uint32_t h = scatter(i + 5000u);
        int32_t x = (int32_t)(h % W), y = (int32_t)(h >> 9 & 127u) * 92 / 128;
        if (y >= top && y < top + STRIP) add(at(x, y), 0xd0e8ff, 70u + (h >> 20 & 127u), 0);
    }
    for (int32_t k = 0; k < 2; k++)
        for (int32_t x = 0; x < W; x++) {
            int32_t edge = aurora_edge(x, v->ms, k), light = clampi(aurora_light(x, v->ms, k) + loud + near[x / 4] + v->touch / 3, 0, 330), tall = 34 + light / 7 + v->touch / 8;
            int32_t from = edge - tall < top ? top : edge - tall, to = edge + 5 < top + STRIP ? edge + 5 : top + STRIP;
            for (int32_t y = from; y < to; y++) {
                int32_t up = edge - y, t = up < 0 ? light * (5 + up) / 5 : light * (tall - up) / tall;
                add(at(x, y), mix(0x30ff90, k ? 0xd040c0 : 0x5060ff, up * 300 / tall), (uint32_t)(t * t >> 8), DITHER[y & 3][x & 3]);
            }
            for (int32_t y = ICE < top ? top : ICE; y < top + STRIP; y++)          /* the ice gives some of it back */
                add(at(x, y), 0x28d080, (uint32_t)(light * (150 - y) / 260), DITHER[y & 3][x & 3]);
        }
    for (int32_t x = 0; x < W; x++) {                  /* mountains */
        uint32_t w = (uint32_t)x * 40u + v->ms / 40u;
        int32_t ridge = ICE - 9 - turn(w) / 40 - turn(w * 3u + 500u) / 70 - turn(w * 7u) / 130;
        box(x, ridge, 1, 3, 0x7cb0b8);
        box(x, ridge + 3, 1, ICE - ridge - 3, 0x1c3c4c);
    }
    for (int32_t i = 0; i < 9; i++) {                  /* cracks run towards the horizon */
        int32_t lean = (i - 4) * 90 - (int32_t)(v->ms / 30u % 90u);
        for (int32_t y = ICE + 3 < top ? top : ICE + 3; y < top + STRIP; y++)
            box(120 + lean * (y - ICE + 6) / 40 + turn((uint32_t)(y * 700 + i * 999)) / 130, y, 1 + (y - ICE) / 22, 1, 0x0c2430);
    }
    int32_t lead = 226 - (int32_t)(v->since / 40u % 420u);     /* the team pulls to the left */
    for (int32_t i = 0; i < 6; i++) {
        int32_t x = lead + i * 14, run = turn(v->ms * 9u + (uint32_t)i * 1500u) / 80, y = 116 - (run > 0 ? 1 : 0);
        box(x, y, 9, 4, 0x06060a); box(x - 3, y - 3, 4, 4, 0x06060a); box(x + 9, y - 2, 2, 3, 0x06060a);
        limb(x + 1, y + 4, x + 1 - run, y + 8, 1, 0x06060a); limb(x + 7, y + 4, x + 7 + run, y + 8, 1, 0x06060a);
        box(x + 9, y + 1, 6, 1, 0x06060a);
    }
    box(lead + 86, 121, 25, 2, 0x06060a); box(lead + 88, 115, 17, 5, 0x06060a);
    box(lead + 108, 105, 5, 14, 0x06060a); box(lead + 108, 100, 5, 5, 0x06060a);
    glow(lead + 106, 110, 13, 0xffb050, 200);
}

/* ---- 12. DEEP BELLS: a world with rings. Every note lights a star. */
static uint8_t dome[256];                              /* the depth of a ball: sqrt(1 - i / 256) */
static void scene_planet(const View *v)
{
    if (!dome[0]) for (int32_t i = 0; i < 256; i++) dome[i] = (uint8_t)clampi(root(65280 - i * 255), 1, 255);
    enum { R = 47 };
    int32_t cx = 108 + turn(v->ms / 26u) / 16, cy = 74 + turn(v->ms / 33u + 900u) / 40;
    sky(0x06060e, 0x0a0818, 0x140a1c, 80);
    glow(200, 20, 90, 0x5c2070, 80);
    glow(30, 130, 80, 0x103c70, 90);
    for (uint32_t i = 0; i < 120u; i++) {
        uint32_t h = scatter(i + 7000u), near = h >> 28 & 3u;
        int32_t x = (int32_t)(((h & 1023u) + v->ms / (260u - near * 70u)) % W), y = (int32_t)((h >> 10) % H);
        if (y >= top && y < top + STRIP) add(at(x, y), h >> 24 & 1u ? 0xffe0c0 : 0xc0d8ff, 60u + near * 60u, 0);
    }
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t age = (int32_t)(v->ms - spark[i].born), power = age < 90 ? age * 3 : 256 - (age - 90) / 10;
        if (!spark[i].live || power <= 0) continue;
        int32_t x = across(spark[i].place), y = 12 + (int32_t)(scatter(spark[i].place + spark[i].born) % 104u), arm = 3 + power / 14;
        Col c = spark[i].place & 1u ? 0xffd8f0 : 0xc8e0ff;
        glow(x, y, 6 + power / 14, c, power);
        box(x - arm, y, 2 * arm + 1, 1, mix(0x181428, c, power));
        box(x, y - arm, 1, 2 * arm + 1, mix(0x181428, c, power));
        box(x - 1, y - 1, 3, 3, mix(0x181428, 0xffffff, power));
    }
    if (v->touch) glow(cx, cy, R + 40, 0x9070ff, v->touch);
    for (int32_t y = top; y < top + STRIP; y++) {
        const uint8_t *d = DITHER[y & 3];
        for (int32_t x = 0; x < W; x++) {
            int32_t dx = x - cx, dy = y - cy, tilt = dy * 4 + dx, e = dx * dx + tilt * tilt, rr = dx * dx + dy * dy;
            int32_t ball = rr < R * R;
            if (ball && (tilt < 0 || e < 66 * 66 || e > 112 * 112)) {
                int32_t z = dome[rr * 256 / (R * R)], light = clampi((-dx * 150 - dy * 70) / R + z * 5 / 8, 6, 256);
                int32_t band = dy * 2 + dx / 2 + turn((uint32_t)(dx * 40) + v->ms / 2u) * (z / 32) / 700;
                Col c = mix(0xe8b478, 0x9c5434, 128 + turn((uint32_t)(band * 150)) / 3 + turn((uint32_t)(band * 410)) / 6);
                if (e > 66 * 66 - 1500 && tilt < 0 && tilt > -30) c = mix(c, 0x180c10, 120);     /* the rings' shadow */
                *at(x, y) = pack(mix(0x060408, c, light), d[x & 3]);
            } else if (e >= 66 * 66 && e <= 112 * 112 && !(ball && tilt < 0)) {
                uint32_t groove = scatter((uint32_t)e >> 8);
                int32_t t = 70 + (int32_t)(groove & 127u);
                if ((e >> 8) == 34 || (e >> 8) == 35) continue;                    /* the gap */
                if (dx > 0 && tilt < 0 && dx * 2 + dy * 6 < 190 && dx < 96) t /= 5; /* the ball's shadow */
                *at(x, y) = pack(mix(swap16(*at(x, y)) ? 0x140c14 : 0x08060c, 0xf0d0a8, t), d[x & 3]);
            }
        }
    }
    int32_t mx = 290 - (int32_t)(v->ms / 38u % 380u), my = 34 + mx / 9;                         /* a moon, a probe */
    disc(mx, my, 6, 0x4c4850, H);
    disc(mx - 1, my - 1, 5, 0xc8c0b8, H);
    int32_t px = (int32_t)(v->ms / 55u % 340u) - 50, py = 118 - px / 7;
    box(px - 7, py, 6, 3, 0x6078a0); box(px + 3, py, 6, 3, 0x6078a0); box(px - 1, py - 1, 4, 5, 0xe0d8c0);
    if (v->ms / 200u % 6u == 0u) glow(px + 1, py - 2, 9, 0xff4030, 256);
}

static void sail(int32_t x, int32_t y, int32_t w, int32_t h, int32_t wind, int32_t lean, Col lit, Col shade)
{
    for (int32_t j = 0; j < h; j++) {                  /* a square sail, filled from the left */
        int32_t belly = wind * j * (h - j) * 4 / (h * h), half = w / 2 + j * w / (h * 8), mid = x + belly - (y + j - 100) * lean / 256;
        box(mid - half, y + j, half, 1, lit);
        box(mid, y + j, half, 1, mix(lit, shade, 90 + j * 100 / h));
    }
    box(x - w / 2 - 2 - (y - 100) * lean / 256, y - 1, w + 4, 1, 0x140c0c);
}

/* ---- 11. NEW WORLD: a ship under full sail. Every note sends a gull from the masts. */
static void scene_ship(const View *v)
{
    static const Col WATER[4] = {0x7c4c54, 0x4c3450, 0x28243c, 0x100f20};
    sky(0x141c3c, 0x9c4c54, 0xffc070, 74);
    glow(60, 88, 90 + v->touch / 4, 0xffa050, 170 + (int32_t)(v->level >> 2) + v->touch / 2);
    disc(60, 86, 15 + v->touch / 16, 0xfff0d0, 92);
    for (int32_t i = 0; i < 7; i++) {                  /* long clouds, lit from below */
        uint32_t h = scatter((uint32_t)i + 300u);
        int32_t x = (int32_t)(((h & 511u) + v->ms / (90u + (h >> 9 & 63u))) % 400u) - 100, y = 14 + i * 9;
        for (int32_t j = 0; j < 5; j++) {
            int32_t half = 20 + (int32_t)(h >> 16 & 31u) - (j - 2) * (j - 2) * 5;
            box(x - half, y + j, 2 * half + j * 9, 1, mix(0x2c2444, 0xf08858, j * 40 + i * 14));
        }
    }
    int32_t heave = turn(v->ms * 7u / 8u) / 60, lean = turn(v->ms * 7u / 8u + 1100u) / 9 + 8;
    int32_t x = 150 + turn(v->ms / 40u) / 12, y = 108 + heave;
    for (int32_t layer = 0; layer < 4; layer++) {
        if (layer == 2) {                              /* the ship sails between the waves */
            for (int32_t m = 0; m < 3; m++) {
                int32_t mx = x - 34 + m * 31, height = m == 1 ? 82 : 68;
                limb(mx - (y - 100) * lean / 256, y, mx + (height - 8) * lean / 256, y - height, 2, 0x140c0c);
                for (int32_t s = 0; s < 3; s++) {
                    int32_t w = 26 - s * 6 + (m == 1 ? 4 : 0), tall = m == 1 ? 25 : 20;
                    sail(mx + 1, y - 9 - (s + 1) * tall, w, tall - 2, 5 + turn(v->ms + (uint32_t)(m * 700 + s * 300)) / 120, lean, 0xffe0b0, 0x8c4c48);
                }
                box(mx + 2 + (height - 8) * lean / 256, y - height - 1, 9 + turn(v->ms * 6u) / 100, 3, 0xc02820);
            }
            for (int32_t j = 0; j < 14; j++)           /* the hull, high at the stern */
                box(x - 52 + j * 3 / 2, y - 6 + j + (j < 4 ? 2 : 0), 98 - j * 2, 1, j == 4 ? 0xc89050 : 0x1c1010);
            box(x - 52, y - 14, 20, 10, 0x1c1010);
            for (int32_t i = 0; i < 3; i++) box(x - 49 + i * 6, y - 11, 3, 3, 0xffc860);
            limb(x + 44, y - 4, x + 66, y - 13, 2, 0x140c0c);
        }
        for (int32_t i = 0; i < W; i++) {
            uint32_t w = (uint32_t)(i * (34 - layer * 7)) - v->ms * (uint32_t)(layer + 2) / 4u;
            int32_t crest = 92 + layer * 13 + (turn(w) + turn(w * 2u + 800u) / 3) * (layer + 1) / 130;
            if (crest >= top + STRIP) continue;
            box(i, crest, 1, 1, mix(WATER[layer], 0xffd0a0, 150 - layer * 30));
            box(i, crest + 1, 1, H + 24 - crest, WATER[layer]);
        }
    }
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t age = (int32_t)(v->ms - spark[i].born), way = i & 1u ? 1 : -1, far = age / 30;
        if (!spark[i].live || age > 3600) continue;
        int32_t gx = x - 34 + (int32_t)(spark[i].place % 3u) * 31 + way * far + turn((uint32_t)age * 2u) / 40, gy = 44 - far / 2 + turn((uint32_t)age * 3u) / 60;
        int32_t flap = turn(v->ms * 9u + i * 900u) / 70, fade = clampi(age < 250 ? age : (3600 - age) / 3, 0, 256);
        Col c = mix(0x9c5c58, 0xfff8f0, fade);
        for (int32_t k = 1; k < 7; k++) {              /* two wings, one stroke each */
            int32_t lift = k < 4 ? k * flap / 3 : flap - (k - 3) * (flap - 3) / 4;
            box(gx + k, gy - lift, 1, 2, c);
            box(gx - k, gy - lift, 1, 2, c);
        }
        box(gx - 1, gy, 3, 2, c);
    }
    for (int32_t j = 0; j < 16; j++) {                 /* the sun on the water */
        int32_t half = 4 + j + turn(v->ms * 3u + (uint32_t)j * 1300u) / 40;
        if (half > 0) box(60 - half, 94 + j * 3, 2 * half, 1, mix(0xffc070, 0x7c4c54, j * 14));
    }
}

static void runner(int32_t x, int32_t y, uint32_t phase, int32_t way, Col vest, Col dark)
{
    /* way 1 stands on the ground, -1 is the reflection in the wet sand */
    int32_t lift = (turn(phase * 2u) + 255) / 130, hip = y - way * (15 + lift), neck = hip - way * 13;
#define SPOT(px, py, a, n) int32_t px##2 = px + turn(a) * (n) / 256, py##2 = py + way * turn((a) + 1024u) * (n) / 256
    for (int32_t k = 0; k < 2; k++) {
        uint32_t p = phase + (uint32_t)k * 2048u, thigh = (uint32_t)(turn(p) * 2 + 120);
        int32_t bend = 330 + turn(p + 1200u) * 5 / 4 + 320;
        int32_t kx = x, ky = hip;
        SPOT(kx, ky, thigh, 9);
        limb(kx, ky, kx2, ky2, 3, dark);
        SPOT(kx2, ky2, thigh - (uint32_t)bend, 9);
        limb(kx2, ky2, kx22, ky22, 2, dark);
        box(kx22, ky22, 4, 2, dark);
        uint32_t arm = (uint32_t)(-turn(p) * 2 + 60);
        int32_t ax = x + 2, ay = neck + way * 3;
        SPOT(ax, ay, arm, 6);
        limb(ax, ay, ax2, ay2, 2, dark);
        SPOT(ax2, ay2, arm + 1050u, 6);
        limb(ax2, ay2, ax22, ay22, 2, dark);
    }
#undef SPOT
    limb(x, hip, x + 2, neck, 4, vest);
    box(x - 1, way > 0 ? hip - 1 : hip - 2, 6, 4, vest);
    disc(x + 5, neck - way * 4, 3, dark, H + 24);
}

static void scene_runners(const View *v)
{
    static const uint8_t PLACE[5] = {34, 78, 118, 166, 208};
    static const Col HAIR[5] = {0x503828, 0x2c1c18, 0x6c4c30, 0x382820, 0x241814};
    uint32_t t = v->ms;
    sky(0x7c98a8, 0xd8c8b0, 0xb09878, 62);
    glow(188, 40, 84, 0xfff0c8, 74 + (int32_t)(v->level >> 3));
    disc(188, 40, 13, 0xfffcf0, H);
    for (int32_t i = 0; i < W; i++) {                  /* a town and dunes, far behind */
        uint32_t w = (uint32_t)i + t / 50u, h = scatter(w / 13u);
        int32_t dune = 57 - turn(w * 17u) / 60 - ((h & 3u) == 0u ? 4 + (int32_t)(h >> 4 & 7u) : 0);
        box(i, dune, 1, 66 - dune, 0x8c9698);
    }
    for (int32_t y = 64 < top ? top : 64; y < top + STRIP; y++) {
        int32_t deep = y - 64;
        if (y < 88) row_fill(y, mix(0x587888, 0x98aca8, deep * 10 + turn((uint32_t)(deep * deep * 40) + t / 2u) / 6));
        else row_fill(y, mix(0xb8a88c, 0x7c6448, (y - 88) * 4));                  /* wet sand */
    }
    for (int32_t k = 0; k < 4; k++)                    /* breakers roll in */
        for (int32_t i = 0; i < W; i++) {
            uint32_t w = (uint32_t)i * 26u + (uint32_t)k * 1700u + t / 3u;
            int32_t roll = (int32_t)((t / 28u + (uint32_t)k * 15u) % 60u), y = 68 + roll / 2 + turn(w) / 90 + turn(w * 3u) / 200;
            int32_t foam = turn(w * 5u + t) > -120 ? 1 + roll / 14 : 0;
            if (foam) box(i, y, 1, foam, mix(0x98aca8, 0xffffff, 110 + roll * 2));
        }
    for (int32_t i = 0; i < W; i += 2) {               /* the thin edge of the last wave */
        int32_t y = 96 + turn((uint32_t)i * 23u + t / 4u) / 60 + turn(t / 2u) / 50;
        box(i, y, 2, 1, 0xf4f0e4);
        box(i, y - 3, 2, 3, 0xa8a898);
    }
    for (int32_t i = 0; i < 5; i++) {                  /* slow motion */
        uint32_t phase = t * 5u / 2u + (uint32_t)i * 1370u;
        int32_t x = PLACE[i] + turn(t / 9u + (uint32_t)i * 800u) / 22, y = 114 + (i * 7 & 7);
        runner(x, y + 4, phase, -1, 0xb4a890, 0x6c5844);
        for (int32_t s = 0; s < 5; s++) {              /* water off the feet */
            uint32_t age = (phase + (uint32_t)s * 230u) & 2047u;
            box(x - 7 - (int32_t)age / 170 - s * 2, y - (int32_t)(age * (1500u - (age < 1500u ? age : 1500u)) / 62000u), 1, 1, 0xfffcf0);
        }
        runner(x, y, phase, 1, 0xfcf8ec, HAIR[i]);
    }
}

/* ---- a window in the rain. The lights of the city are out of focus behind it; lean on a key and
 * they drift further apart. Every note starts a drop down the glass. */
static void blur(int32_t cx, int32_t cy, int32_t r, Col c, int32_t power)      /* a light out of focus: a disc, a little brighter at its rim */
{
    if (cy + r < top || cy - r >= top + STRIP || cx + r < 0 || cx - r >= W) return;
    int32_t square = r * r, soft = power * 128 / square;
    for (int32_t y = cy - r < top ? top : cy - r; y <= cy + r && y < top + STRIP; y++) {
        int32_t dy = y - cy, half = root(square - dy * dy), x = cx - half < 0 ? 0 : cx - half, end = cx + half < W ? cx + half : W - 1;
        const uint8_t *d = DITHER[y & 3];
        for (uint16_t *p = at(x, y); x <= end; x++, p++) {
            int32_t far = (x - cx) * (x - cx) + dy * dy, edge = square - far;
            int32_t t = power * 5 / 8 + (far * soft >> 8);
            add(p, c, (uint32_t)(edge < r ? t * edge / r : t), d[x & 3]);
        }
    }
}

static void drop(int32_t x, int32_t y, int32_t r, Col below, int32_t shine)    /* the world hangs upside down in it */
{
    for (int32_t j = -r; j <= r; j++) {
        int32_t half = root(r * r + r - j * j);
        if (r > 3 && j < 0) half = half * (r + r / 2 + j) / (r + r / 2);        /* the large ones hang */
        box(x - half, y + j, 2 * half + 1, 1, mix(0x0a1018, below, 40 + (j + r) * shine / (2 * r + 1)));
    }
    box(x - r / 2, y - r / 2, 1 + r / 4, 1 + r / 4, 0xe8f4ff);
}

static void scene_window(const View *v)
{
    static const Col LAMP[6] = {0xff7850, 0xff4890, 0x38c8d8, 0xe8f0ff, 0x8868ff, 0xff9c88};
    int32_t loud = (int32_t)v->level, wide = v->touch / 9;
    sky(0x060a16, 0x141a38, 0x2a1c34, 78);
    glow(120, 96, 118, 0x502858, 120 + loud / 4);
    for (uint32_t i = 0; i < 38u; i++) {               /* near ones are large and pass quickly */
        uint32_t h = scatter(i + 90u), close = i / 13u, slow = 210u - close * 70u;
        int32_t x = (int32_t)((i * 61u + (h & 31u) + v->ms / slow) % 290u) - 25, y = 74 + (int32_t)((h >> 10) % (24u + close * 20u)) - (int32_t)((h >> 22) % 34u);
        int32_t r = 4 + (int32_t)close * 4 + (int32_t)(h >> 20 & 3u) + wide * (1 + (int32_t)close) / 2;
        int32_t power = 120 - (int32_t)close * 26 + (int32_t)(h >> 17 & 31u) + turn(v->ms / 3u + h) / 14 + loud / 6;
        for (uint32_t k = 0; k < 6u; k++) {            /* the lights near a note answer it */
            int32_t age = (int32_t)(v->ms - spark[k].born), far = x - across(spark[k].place);
            if (spark[k].live && age < 1200 && far > -30 && far < 30) power += (1200 - age) / 14;
        }
        blur(x, y, r, LAMP[(h >> 5) % 6u], clampi(power - wide * 4, 24, 190));
    }
    for (uint32_t i = 0; i < 10u; i++) {               /* cars, far below */
        int32_t x = (int32_t)((scatter(i + 40u) + v->ms / (17u + i)) % 300u) - 30;
        blur(i & 1u ? x : W - x, 122 + (int32_t)(i % 3u) * 4, 4 + wide / 2, i & 1u ? 0xff3028 : 0xf0f0ff, 150);
    }
    for (uint32_t i = 0; i < 64u; i++) {               /* drops that stay for a while */
        uint32_t h = scatter(i * 3u + 11u + (v->ms + i * 700u) / 9000u * 57u);
        int32_t r = i < 40u ? 1 : 2 + (int32_t)(h >> 28 & 3u) / 2;
        drop((int32_t)((i * 53u + (h & 31u)) % W), (int32_t)((h >> 9) % 136u), r, LAMP[(h >> 20) % 6u], 150);
    }
    for (uint32_t i = 0; i < 11u; i++) {               /* and drops that run: they stop, gather, and run on */
        uint32_t born = i < 6u ? spark[i].born : 0, t = i < 6u ? v->ms - born : v->ms + i * 2310u, life = i < 6u ? 3400u : 7000u;
        if (i < 6u && (!spark[i].live || t >= life)) continue;
        uint32_t h = scatter(i < 6u ? spark[i].place * 7u + born : i * 131u + t / life);
        t %= life;
        int32_t f = (int32_t)(t * 256u / life), y = f * f * 170 / 65536 + turn(t * 3u) / 60 - 8, x0 = i < 6u ? across(spark[i].place) : (int32_t)(h % W);
        for (int32_t j = 0; j < y; j += 2) {           /* the way it came is wiped clear */
            int32_t bend = turn((uint32_t)(j * 38) + h) / 60;
            if (j + 2 > top && j < top + STRIP) for (int32_t k = 0; k < 2; k++)
                if (j + k >= top && j + k < top + STRIP) for (int32_t q = 0; q < 2; q++)
                    if (x0 + bend + q >= 0 && x0 + bend + q < W) add(at(x0 + bend + q, j + k), 0x90a8c8, (uint32_t)clampi(130 - (y - j), 30, 130), 0);
        }
        drop(x0 + turn((uint32_t)(y * 38) + h) / 60, y, 5, LAMP[(h >> 20) % 6u], 256);
    }
}

/* ---- a signal from far away: what you play becomes a range of mountains, line after line. */
enum { LINES = 26, POINTS = 61, LINE_MS = 150 };
static void scene_signal(const View *v)
{
    static uint8_t range[LINES][POINTS];
    static uint32_t drawn, born, newest;
    if (v->ms != drawn) {                              /* once a frame */
        drawn = v->ms;
        if (v->ms - born > LINE_MS * LINES) born = v->ms;
        while (v->ms - born >= LINE_MS) {
            born += LINE_MS;
            uint8_t *line = range[++newest % LINES];
            for (int32_t i = 0; i < POINTS; i++) {
                int32_t sum = (int32_t)(scatter(newest * 61u + (uint32_t)i) & 7u) * (24 + (int32_t)v->level) / 90;
                for (int32_t k = 0; k < 27; k++) {
                    int32_t far = i - 4 - k * 2, tall = v->keys >> k & 1u ? 78 + v->touch / 2 : v->chord >> k & 1u ? 24 : 0;
                    if (tall && far * far < 16) sum += tall * (16 - far * far) / 16 * (12 + (int32_t)(scatter(newest + (uint32_t)(k * 9)) & 7u)) / 16;
                }
                line[i] = (uint8_t)clampi(sum, 0, 235);
            }
        }
    }
    for (int32_t y = top; y < top + STRIP; y++) row_fill(y, mix(0x060614, 0x0c0a1c, y));
    for (uint32_t i = 0; i < 50u; i++) {
        uint32_t h = scatter(i + 800u);
        int32_t x = (int32_t)(h % W), y = (int32_t)(h >> 10 & 31u);
        if (y >= top && y < top + STRIP) add(at(x, y), 0xc0c8ff, 40u + (h >> 20 & 127u), 0);
    }
    int32_t part = (int32_t)((v->ms - born) * 256u / LINE_MS);
    for (int32_t j = LINES - 2; j >= 0; j--) {         /* from the far side to the near one: each hides what is behind it */
        const uint8_t *line = range[(newest + LINES * 4u - (uint32_t)j) % LINES];
        int32_t depth = j * 256 + part, base = 141 - depth * 98 / (LINES * 256), scale = 256 - depth * 150 / (LINES * 256);
        if (base < top - 1 || base - 236 * scale / 640 > top + STRIP) continue;
        int32_t in = (W - W * scale * 3 / 4 / 256 - W / 4) / 2, before = -1, fresh = j < 3 ? 256 - depth / 3 : 0;
        Col c = mix(mix(0xf4f0ff, 0x5848c0, depth / 22), 0xff70b0, fresh);
        for (int32_t x = in; x < W - in; x++) {
            int32_t at60 = (x - in) * (POINTS - 1) * 256 / (W - 2 * in), i = at60 >> 8, f = at60 & 255;
            int32_t y = base - (line[i] * (256 - f) + line[i + 1] * f) / 256 * scale / 640;
            if (before < 0) before = y;
            int32_t high = y < before ? y : before, low = y < before ? before : y;
            box(x, y + 1, 1, base - y, 0x080814);
            box(x, high, 1, low - high + 1, c);
            before = y;
        }
    }
}

/* ---- the camera: enlarge part of the picture, whole pixels only */
static void enlarge(const View *v)
{
    static uint16_t source[W];
    int32_t zoom = v->zoom;
    for (int32_t row = STRIP - 1, held = -1; row >= 0; row--) {
        if (row / zoom != held) {
            held = row / zoom;
            memcpy(source, cv_px + held * W, sizeof source);
        }
        uint16_t *p = cv_px + row * W;
        for (int32_t x = 0, from = v->x; x < W; from++)
            for (int32_t i = 0; i < zoom && x < W; i++) p[x++] = source[from];
    }
}

static void scanner(const View *v)
{
    uint32_t step = v->since % 2400u;
    for (int32_t y = top; y < top + STRIP; y++)
        for (int32_t x = 0; x < W; x++)
            if (x % 40 == 0 || y % 36 == 0 || (y & 3) == 3) add(at(x, y), 0x3090c0, (y & 3) == 3 ? 24 : 90, 0);
    if (step < 160u) for (int32_t y = top; y < top + STRIP; y++) for (int32_t x = 0; x < W; x++) add(at(x, y), 0xa0e0ff, 160u - step, 0);
    int32_t gap = 26 + clampi(700 - (int32_t)step, 0, 700) / 12;       /* the frame closes in on the next detail */
    for (int32_t k = 0; k < 2; k++) {
        int32_t x = k ? 119 + gap * 4 / 3 : 120 - gap * 4 / 3, in = k ? -9 : 0;
        box(x, 72 - gap, 2, 10, 0xd0f4ff); box(x, 62 + gap, 2, 10, 0xd0f4ff);
        box(x + in, 72 - gap, 11, 2, 0xd0f4ff); box(x + in, 70 + gap, 11, 2, 0xd0f4ff);
    }
    char text[24] = "X", *t = text + 1;
    fmt_int(t, 100 + v->x * 7 + (int32_t)(step / 90u)); t += str_len(t);
    str_cpy(t, " Y", 4); t += 2;
    fmt_int(t, 100 + v->y * 7 + (int32_t)(step / 130u)); t += str_len(t);
    str_cpy(t, " *", 4); t += 2;
    fmt_int(t, v->zoom);
    cv_oy = -top;
    box(4, 122, 12 + text_w(&FONT_S, text), 19, 0x061018);
    cv_text(10, 124, &FONT_S, text, swap16(pack(0xb0e8ff, 0)));
    cv_oy = 0;
}

/* ---- the film: what plays when nobody does */
typedef struct { uint8_t scene, zoom, x0, y0, x1, y1, seconds, scan; } Shot;
static const Shot FILM[] = {
    {FLIGHT,   1,   0,  0,   0,  0, 13, 0}, {WINDOW,   1,   0,  0,   0,  0, 11, 0}, {AURORA,   1,   0,  0,   0,  0, 10, 0},
    {RUNNERS,  1,   0,  0,   0,  0, 12, 0}, {SUNSET,   1,   0,  0,   0,  0, 16, 0}, {TEMPLE,   2, 100, 30,   0, 40, 10, 0},
    {PIANO,    1,   0,  0, 220, 53, 12, 1}, {SIGNAL,   1,   0,  0,   0,  0, 13, 0},
    {PLANET,   1,   0,  0,   0,  0, 13, 0}, {STREET,   2,   0, 66,   0, 66,  9, 0},
    {SHIP,     1,   0,  0,   0,  0, 13, 0}, {EYE,      3,  76, 40,  86, 52,  7, 0},
    {AURORA,   2,   0,  6, 110, 60, 11, 0}, {FLIGHT,   2,  40, 20,  80, 40,  8, 0},
    {RUNNERS,  2,  20, 60,  90, 66,  8, 0}, {PYRAMIDS, 2, 104, 58,  24, 10, 10, 0},
    {PLANET,   2, 110, 10,  10, 50, 11, 0}, {CITY,     2,   8, 24, 104, 36,  8, 0},
    {SHIP,     2,  70, 60,  60, 12, 10, 0}, {ROOF,     2,  40, 60,  70,  6,  8, 0},
    {PIANO,    2, 116, 30,   0, 44, 10, 0}, {ROOM,     2,  20, 10,  60, 56,  9, 0}, {WINDOW,   2,  20, 10, 100, 60,  9, 0},
    {TEMPLE,   1,   0,  0,   0,  0, 10, 0},
};
enum { SHOTS = sizeof FILM / sizeof FILM[0] };

/* A chord change cuts the film, unless the shot has only begun or tells something to its end. */
static int may_cut(uint32_t shot, uint32_t since)
{
    const Shot *f = &FILM[shot % SHOTS];
    return since > (f->scan || f->scene == SUNSET ? f->seconds * 750u : 2600u);
}

/* Point the camera for this moment of a shot. Returns 0 when the shot is over. */
static int film_shot(View *v, uint32_t shot)
{
    const Shot *f = &FILM[shot % SHOTS];
    uint32_t length = f->seconds * 1000u, t = v->since * 256u / length;
    if (v->since >= length) return 0;
    v->scene = f->scene;
    v->scan = f->scan;
    v->zoom = f->zoom;
    if (f->scene == SUNSET) v->dusk = (uint16_t)clampi((int32_t)(v->since / 13u), 0, 1024);     /* an evening in 13 seconds */
    if (f->scan) {                                      /* one step closer every 2.4 seconds */
        v->zoom = (uint8_t)clampi(1 + (int32_t)(v->since / 2400u), 1, 4);     /* 24 rows divide by these */
        v->x = (uint8_t)(f->x1 * (v->zoom - 1) / v->zoom);
        v->y = (uint8_t)(f->y1 * (v->zoom - 1) / v->zoom);
        return 1;
    }
    if (f->scene == STREET && f->zoom > 1u) {           /* walk along with whoever is in the street */
        int32_t x = walk_right(v->ms);
        if (x < 0 || x > 240) x = walk_left(v->ms);
        v->x = (uint8_t)clampi(x - 60, 0, 120);
        v->y = f->y0;
        return 1;
    }
    v->x = (uint8_t)(f->x0 + ((f->x1 - f->x0) * (int32_t)t >> 8));
    v->y = (uint8_t)(f->y0 + ((f->y1 - f->y0) * (int32_t)t >> 8));
    return 1;
}

/* TONE is the light of the picture, and a large HALL fills it with mist. */
static void grade(const View *v)
{
    int32_t gain = !v->tone ? 256 : v->tone < 54 ? 256 - (54 - v->tone) * 5 / 2 : 256 + (v->tone - 54) * 11 / 4;
    int32_t mist = v->hall > 72 ? (v->hall - 72) * 4 : 0;
    if (gain != 256) for (uint16_t *p = cv_px, *end = cv_px + W * STRIP; p < end; p++) {
        uint32_t c = swap16(*p), r = (c >> 11) * (uint32_t)gain >> 8, g = (c >> 5 & 63u) * (uint32_t)gain >> 8, b = (c & 31u) * (uint32_t)gain >> 8;
        *p = swap16((r > 31u ? 31u : r) << 11 | (g > 63u ? 63u : g) << 5 | (b > 31u ? 31u : b));
    }
    for (int32_t y = top; y < top + STRIP && mist; y++) {
        int32_t bank = 150 + turn((uint32_t)(y * 61) + v->ms / 5u) / 3 + turn((uint32_t)(y * 137) - v->ms / 7u) / 5;
        for (int32_t x = 0; x < W; x++) {
            int32_t t = (bank + turn((uint32_t)(x * 19 + y * 30) + v->ms / 4u) / 4) * mist / 256 * (y + 60) / 190 + DITHER[y & 3][x & 3] - 3;
            if (t > 0) blend(at(x, y), 0x7c8cac, t);
        }
    }
}

/* ---- one strip */
enum { TITLE_MS = 2200, FADE = 112 };
static void scene_strip(uint32_t strip, const View *v)
{
    static void (*const SCENE[])(const View *) = {scene_city, scene_eye, scene_street, scene_sunset,
                                                  scene_roof, scene_room, scene_piano, scene_temple, scene_pyramids, scene_aurora,
                                                  scene_ship, scene_planet, scene_window, scene_signal, scene_flight, scene_runners};
    if (!strip) {
        if (!distance[255]) build_city();
        if (scene_seen != v->scene) {
            scene_seen = v->scene;
            cuts++;
            for (uint32_t i = 0; i < 6u; i++) spark[i].live = 0;
        }
        /* A note, or now and then nobody at all, sets something off. */
        int beat = v->film && v->beat != beat_seen;    /* in the film the pulse sets things off too */
        beat_seen = v->beat;
        if (v->serial != serial_seen || beat || v->ms - spark[(spark_next + 5u) % 6u].born > (v->film ? 1400u : 2600u)) {
            uint32_t own = v->serial == serial_seen;
            serial_seen = v->serial;
            spark[spark_next].born = v->ms;
            spark[spark_next].live = 1;
            spark[spark_next].place = own ? (uint8_t)(scatter(v->ms) & 127u) : v->note;
            spark_next = (spark_next + 1u) % 6u;
        }
    }
    cv_begin(W, STRIP, C_BLACK);
    if (v->zoom > 1u) {
        top = v->y + (int32_t)(strip * STRIP / v->zoom);
        SCENE[v->scene](v);
        enlarge(v);
        top = (int32_t)strip * STRIP;
    } else {
        top = (int32_t)strip * STRIP;
        SCENE[v->scene](v);
    }
    if (v->tone | v->hall) grade(v);
    /* The weather can be seen where the sky is open. The street and the roof have rain of their own. */
    static const int8_t OPEN[SCENES] = {[CITY] = -12, [TEMPLE] = 24, [PYRAMIDS] = -16, [SHIP] = 30, [FLIGHT] = -22, [SUNSET] = 10};
    if (v->wet && OPEN[v->scene]) {
        rain(v->ms, v->wet / 4u, OPEN[v->scene], 0xa8c0e8, 60u + v->wet / 3u);
        rain(v->ms * 3u / 2u + 5000u, v->wet / 9u, OPEN[v->scene], 0xd0e0f4, 60u + v->wet / 2u);
    }
    if (v->flash) {                                    /* lightning reaches every room that has a window */
        static const uint8_t REACH[SCENES] = {[CITY] = 150, [EYE] = 50, [STREET] = 120, [SUNSET] = 130, [ROOF] = 170, [ROOM] = 120,
                                              [PIANO] = 60, [TEMPLE] = 60, [PYRAMIDS] = 140, [FLIGHT] = 120, [AURORA] = 90,
                                              [SHIP] = 140, [RUNNERS] = 60, [WINDOW] = 130};
        int32_t power = v->flash * REACH[v->scene] >> 8;
        for (int32_t y = top; y < top + STRIP; y++) {
            int32_t t = power * (220 - y) / 220;
            if (t > 4) for (int32_t i = 0; i < W; i++) blend(at(i, y), 0xc8d8ff, t);
        }
    }
    if (v->scan) scanner(v);
    cv_oy = -top;
    if (*v->title && v->since < TITLE_MS) {            /* the title: the picture dims, the letters drift apart */
        int32_t t = (int32_t)v->since, seen = clampi((t < 1600 ? t - 150 : (int32_t)TITLE_MS - t) / 2, 0, 256);
        int32_t space = 40 + t / 48, x = W * 8 - measure(&TITLE, v->title, space) / 2;
        for (int32_t y = top; y < top + STRIP; y++) {
            int32_t far = y < 66 ? 66 - y : y - 66, dim = (150 - far * 3) * seen >> 8;
            if (dim > 0) for (int32_t i = 0; i < W; i++) blend(at(i, y), 0, dim);
        }
        ink(x, 48, &TITLE, v->title, 0xffffff, space, seen, 1);
    }
    cv_oy = 0;
    if (!v->film)                                      /* the picture ends in the black of the screen */
        for (int32_t y = FADE < top ? top : FADE; y < top + STRIP; y++)
            for (int32_t i = 0; i < W; i++)
                blend(at(i, y), 0, (y - FADE + 1) * 256 / (H - FADE) - (DITHER[y & 3][i & 3] - 3) * 2 * (y < H - 1));
    if (v->since < 460u) {                             /* a new picture opens: a blind, an iris, doors, or out of the grain */
        int32_t t = (int32_t)v->since, wide = t * t / 1400 + t / 60;
        for (int32_t y = top; y < top + STRIP; y++) {
            if ((cuts & 3u) == 0u) { if ((y & 11) > t / 38) row_fill(y, 0); continue; }
            for (int32_t x = 0; x < W; x++) {
                int32_t dx = x - W / 2, dy = y - H / 2;
                int shut = (cuts & 3u) == 1u ? dx * dx + dy * dy > wide * wide : (cuts & 3u) == 2u ? (dx < 0 ? -dx : dx) > wide - (int32_t)(y & 3)
                         : (int32_t)DITHER[y & 3][x & 3] * 32 + (int32_t)(scatter((uint32_t)(y / 4 * 60 + x / 4)) & 255u) > t;
                if (shut) *at(x, y) = 0;
            }
        }
    }
}
