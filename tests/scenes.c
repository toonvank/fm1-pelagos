/* SPDX-License-Identifier: GPL-3.0-only */
/* Draw the pictures on the computer with the firmware's own renderer.
 * With a fourth argument it plays the film instead, from FROM_MS to TO_MS.
 * scenes FROM_MS TO_MS STEP_MS: writes raw RGB24 frames, 240 x 144, scene by scene, to stdout. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void lcd_sync(void) {}
static uint16_t screen[240 * 240];
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    for (uint32_t j = 0; j < h; j++) memcpy(screen + (y + j) * 240 + x, px + j * w, w * 2);
}
#define memset fw_memset                 /* the text helpers, beside the computer's own library */
#define memcpy fw_memcpy
#define memcmp fw_memcmp
#include "libc.c"
#undef memset
#undef memcpy
#undef memcmp
#include "gfx.c"
#include "sound.h"
#include "scenes.h"

static void show(void)
{
    for (uint32_t i = 0; i < 240 * 144; i++) {
        uint32_t c = swap16(screen[i]);
        putchar((int)((c >> 11) * 255 / 31)); putchar((int)((c >> 5 & 63) * 255 / 63)); putchar((int)((c & 31) * 255 / 31));
    }
}

int main(int argc, char **argv)
{
    static const char *const TITLE[] = {"CITY BRASS", "SOLO HORN", "RAIN GLASS", "SILK STRINGS", "GHOST CHOIR", "NIGHT BRASS", "DUSTY PIANO", "TIMPANI", "DESERT REED", "ICE VOICE", "NEW WORLD", "DEEP BELLS", "", "", "", ""};
    static const uint8_t TUNE[] = {4, 7, 11, 16, 14, 11, 7, 9};
    if (argc < 4) return 1;
    uint32_t from = (uint32_t)atoi(argv[1]), to = (uint32_t)atoi(argv[2]), step = (uint32_t)atoi(argv[3]);
    if (argc > 4) {
        uint32_t shot = 0, began = 0;
        for (uint32_t ms = 0; ms < to; ms += step) {
            View v = {.ms = ms + 50000, .since = ms - began, .title = "", .sound = (uint8_t)(shot / SHOTS % PATCHES),
                      .chord = 1u << 0 | 1u << 7 | 1u << 11, .level = 90, .note = 60, .film = 1, .wet = 0, .root = 2, .swing = (uint16_t)(ms * 3)};
            if (!film_shot(&v, shot)) { shot++; began = ms; v.since = 0; film_shot(&v, shot); }
            for (uint32_t s = 0; s < STRIPS; s++) { scene_strip(s, &v); cv_blit(0, s * STRIP); }
            if (ms >= from) show();
        }
        return 0;
    }
    for (uint32_t scene = 0; scene < SCENES; scene++)
        for (uint32_t ms = 0; ms < to; ms += step) {
            uint32_t beat = ms / 700, in = ms % 700, key = TUNE[beat % 8];
            View v = {.ms = ms + 20000, .scene = (uint8_t)scene, .sound = (uint8_t)(scene % PATCHES), .since = ms, .title = TITLE[scene],
                      .serial = beat + 1, .note = (uint8_t)(53 + key), .keys = in < 560 ? 1u << key : 0,
                      .chord = 1u << 0 | 1u << 7 | 1u << 11, .level = in < 120 ? 60 + in : 180 - in / 6,
                      .touch = (uint8_t)(beat % 3 == 2 ? in / 6 : 0),
                      .root = (uint8_t)(ms / 6000 * 5 % 12), .swing = (uint16_t)(ms * 3),                       .flash = (uint16_t)(ms % 4000 < 120 ? 256 : ms % 4000 < 420 ? (420 - ms % 4000) * 2 / 3 : 0), .bolt = (uint16_t)(ms / 4000 + 3),
                      .dusk = (uint16_t)(argc < 0 ? 0 : ms / 12 > 1024 ? 1024 : ms / 12)};
            for (uint32_t s = 0; s < STRIPS; s++) { scene_strip(s, &v); cv_blit(0, s * STRIP); }
            if (ms < from) continue;
            show();
        }
    return 0;
}
