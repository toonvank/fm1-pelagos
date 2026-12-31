/* SPDX-License-Identifier: GPL-3.0-only */
/* What the pictures sound like: rain, waves, wind, a city far below, thunder. All of it is
 * shaped noise, mixed in after the hall so that it stays outside the music. */
#pragma once

/* The pictures. The first ones belong to the sounds, in the same order. */
enum { CITY, EYE, STREET, SUNSET, ROOF, ROOM, PIANO, TEMPLE, PYRAMIDS, AURORA, SHIP, PLANET,
       WINDOW, SIGNAL, FLIGHT, RUNNERS, SCENES };

typedef struct {
    uint8_t hiss, body, hum, drops;   /* rain; wind and waves; the rumble below; single drops */
    uint8_t sway, rate;               /* how much it comes and goes, and how often: 1/100 Hz */
    uint16_t centre;                  /* the pitch of the wind, Hz */
    uint8_t whistle, storm;
} Air;
static const Air AIRS[SCENES] = {
    [CITY]     = {  8,  60, 150,   0,  90,   7,  240,  40,  40},
    [EYE]      = {  8, 110,  50,   0, 235,  21,  420,  20,   0},      /* breathing */
    [STREET]   = {150,  70,  60, 150,  50,   9,  700,   0,  50},
    [SUNSET]   = { 40, 170,  60,   0, 240,  10,  460,   0,   0},
    [ROOF]     = { 80, 110,  70,  70, 150,  12,  430,  90,  90},
    [ROOM]     = { 26,  80,  80,  16,  90, 176,  260,   0,  50},      /* the fan */
    [PIANO]    = { 50,  24,  20,   9,  40,  57,  900,   0,   0},      /* the tape */
    [TEMPLE]   = { 10, 130, 120,   0, 190,   8,  340, 120, 150},
    [PYRAMIDS] = {  6,  90, 190,   0, 120,   6,  200,  60,   0},
    [FLIGHT]   = { 10, 130, 170,   0, 120,  16,  260,  60,  30},
    [AURORA]   = {  8, 190,  30,   0, 200,   9,  760, 200,   0},
    [PLANET]   = {  0,  40, 230,   0, 150,   5,  130, 120,   0},
    [SHIP]     = { 40, 180,  90,   0, 230,  17,  380,  30,  40},
    [RUNNERS]  = { 90, 170,  40,   0, 225,  15,  640,   0,   0},
    [WINDOW]   = { 84,  40,  90, 130,  70,   9,  520,   0,  60},      /* rain on the glass */
    [SIGNAL]   = {  0,  46, 200,   0, 150,   6,  150, 120,   0},
};

typedef struct {
    float open, hiss, body, hum, sway, centre, damp;   /* smoothed, 0..1 and Hz */
    float band_l, low_l, band_r, low_r, dull_l, dull_r, deep;
    float bolt, bolt_low, bolt_hum, roll;              /* thunder */
    int32_t bolt_in;                                   /* steps until it reaches us */
    uint32_t seed, slow, other;
    struct { float amp, fall; uint32_t phase, step; float pan; } drop[3];
    uint8_t boom_seen;
    volatile uint8_t flash;                            /* counts lightning, for the picture */
} Weather;

static inline uint32_t dice(uint32_t *seed) { return (*seed = *seed * 1664525u + 1013904223u) >> 8; }

static void render_weather(Weather *w, const Player *p, float *l, float *r)
{
    const Air *air = &AIRS[p->place < SCENES ? p->place : 0];
    float level = p->weather ? (float)p->air[AIR] * .01f : 0.0f;
    const float unit = 1.0f / 255.0f;
    int struck = w->boom_seen != p->boom;
    w->boom_seen = p->boom;
    w->open = follow(w->open, level, 700.0f);
    if (w->open < .001f && !p->weather) { w->open = w->bolt = 0.0f; w->bolt_in = 0; return; }
    w->hiss = follow(w->hiss, (float)air->hiss * unit, 900.0f);
    w->body = follow(w->body, (float)air->body * unit, 900.0f);
    w->hum = follow(w->hum, (float)air->hum * unit, 900.0f);
    w->sway = follow(w->sway, (float)air->sway * unit, 900.0f);
    w->centre = follow(w->centre, (float)air->centre, 900.0f);
    w->damp = follow(w->damp, 1.30f - (float)air->whistle * (1.16f / 255.0f), 900.0f);
    w->slow += (uint32_t)((float)air->rate * (.01f * STEP * HZ_PHASE));
    w->other += (uint32_t)((float)air->rate * (.01f * .618f * STEP * HZ_PHASE));

    /* Thunder: the flash first, the sound after it. REC calls it down as well. */
    float storm = (float)air->storm * unit * (float)p->air[STORM] * .01f;
    if (!w->bolt_in && storm > 0.0f && (struck || (float)(dice(&w->seed) & 0xfffffu) < storm * 260.0f)) {
        w->flash++;
        w->bolt_in = struck ? 180 : 500 + (int32_t)(dice(&w->seed) % 1700u);
    }
    if (w->bolt_in && !--w->bolt_in) w->bolt = 1.0f;

    /* One wave after another, each a little different. */
    float a = .5f + .5f * wave(sinus, w->slow), b = .5f + .5f * wave(sinus, w->other);
    float crest = a * a * (.55f + .75f * b), swell = 1.0f - w->sway + w->sway * crest * 1.5f;
    float cutoff = w->centre * (1.0f + w->sway * (crest * 1.3f - .35f));
    float g = cutoff * (3.14159265f / 44100.0f), a1 = 1.0f / (1.0f + g * (g + w->damp)), a2 = g * a1, a3 = g * a2;
    float open = w->open / 32768.0f, tight = 1.7f * w->damp;
    float hiss = .100f * open * w->hiss * (1.0f - .75f * w->sway + .75f * w->sway * crest * 1.4f);
    float body = .37f * open * w->body * swell * tight, hum = .80f * open * w->hum;
    float bolt = w->bolt * w->bolt, dark = .010f + .075f * bolt;
    if (w->bolt > .001f) {
        w->bolt = follow(w->bolt, 0.0f, 1500.0f);
        w->roll = follow(w->roll, .25f + (float)(dice(&w->seed) & 1023u) * .0016f, 45.0f);
    } else w->bolt = 0.0f;
    bolt = bolt * w->roll * (.4f + .6f * (float)p->air[STORM] * .01f) * 2.3f * open / (.35f + 4.0f * dark);

    uint32_t seed = w->seed;
    float band_l = w->band_l, low_l = w->low_l, band_r = w->band_r, low_r = w->low_r;
    float dull_l = w->dull_l, dull_r = w->dull_r, deep = w->deep, bolt_low = w->bolt_low, bolt_hum = w->bolt_hum;
    for (int j = 0; j < STEP; j++) {
        seed = seed * 1664525u + 1013904223u;
        float n = (float)((int32_t)seed >> 16), m = (float)(int16_t)(seed >> 3);
        float e = n - low_l, bp = a1 * band_l + a2 * e, lp = low_l + a2 * band_l + a3 * e;
        band_l = 2.0f * bp - band_l; low_l = 2.0f * lp - low_l;
        float x = body * bp;
        e = m - low_r; bp = a1 * band_r + a2 * e; lp = low_r + a2 * band_r + a3 * e;
        band_r = 2.0f * bp - band_r; low_r = 2.0f * lp - low_r;
        float y = body * bp;
        dull_l += .30f * (n - dull_l);
        dull_r += .30f * (m - dull_r);
        deep += .017f * (n - deep);
        bolt_low += dark * (m - bolt_low);
        bolt_hum += .055f * (bolt_low - bolt_hum);
        float low = hum * deep + bolt * bolt_hum;
        l[j] += x + hiss * (n - dull_l) + low;
        r[j] += y + hiss * (m - dull_r) + low;
    }
    w->seed = seed;
    w->band_l = band_l; w->low_l = low_l; w->band_r = band_r; w->low_r = low_r;
    w->dull_l = dull_l; w->dull_r = dull_r; w->deep = deep; w->bolt_low = bolt_low; w->bolt_hum = bolt_hum;

    for (int i = 0; i < 3; i++) {                      /* single drops, near by */
        if (w->drop[i].amp < .0004f) {
            uint32_t luck = dice(&w->seed);
            if ((luck & 0x3fffu) >= air->drops * 2u) continue;
            w->drop[i].amp = (.018f + (float)(luck >> 14 & 63u) * .0007f) * w->open;
            w->drop[i].fall = .9935f - (float)(luck >> 20 & 15u) * .0004f;
            w->drop[i].step = (uint32_t)((900.0f + (float)(dice(&w->seed) & 2047u) * 1.4f) * HZ_PHASE);
            w->drop[i].pan = (float)(dice(&w->seed) & 255u) * (1.0f / 255.0f);
            w->drop[i].phase = 0;
        }
        float amp = w->drop[i].amp, pan = w->drop[i].pan;
        uint32_t phase = w->drop[i].phase;
        for (int j = 0; j < STEP; j++) {
            phase += w->drop[i].step;
            amp *= w->drop[i].fall;
            float x = amp * wave(sinus, phase);
            l[j] += x * (1.0f - pan);
            r[j] += x * pan;
        }
        w->drop[i].amp = amp;
        w->drop[i].phase = phase;
        w->drop[i].step += w->drop[i].step >> 8;       /* a drop rises as it closes */
    }
}
