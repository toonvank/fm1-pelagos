/* SPDX-License-Identifier: GPL-3.0-only */
/* Stereo ensemble, optional filtered echo and an eight-line concert hall.
 * The delay memory lives in the FM-1 audio pool. All indices are in frames. */
#pragma once

typedef struct {
    float ensemble[2048], echo[22789];
    float diffuser[4][1024], line[8][4096];
    float damping[8], low, dull, echo_mix;
    float mod[4], delta[4];
    uint32_t lfo[4], time, tape;
} Space;

static void modulate(Space *s)
{
    static const float depth[] = {39.0f, 27.0f, 5.3f, 7.5f};
    static const float rate[] = {.41f, .67f, .167f, .23f};
    for (int j = 0; j < 4; j++) {
        s->lfo[j] += (uint32_t)(rate[j] * (STEP * HZ_PHASE));
        float target = depth[j] * wave(sinus, s->lfo[j]);
        s->delta[j] = (target - s->mod[j]) * (1.0f / STEP);
    }
}

static inline float tap(const float *buffer, uint32_t t, uint32_t mask, float delay)
{
    uint32_t n = (uint32_t)delay;
    float x = buffer[(t - n) & mask];
    return x + (buffer[(t - n - 1u) & mask] - x) * (delay - (float)n);
}

static inline float diffuse(float *buffer, uint32_t t, uint32_t delay, float x)
{
    float y = buffer[(t - delay) & 1023u] - .63f * x;
    buffer[t & 1023u] = x + .63f * y;
    return y;
}

static void space_tick(Space *s, float *l, float *r, float hall, int echo)
{
    uint32_t t = s->time++, e = s->tape;
    for (int j = 0; j < 4; j++) s->mod[j] += s->delta[j];

    float centre = (*l + *r) * .5f;
    s->ensemble[t & 2047u] = centre;
    float a = tap(s->ensemble, t, 2047, 486.0f + s->mod[0]);
    float b = tap(s->ensemble, t, 2047, 671.0f - s->mod[1]);
    float c = tap(s->ensemble, t, 2047, 593.0f + s->mod[1] - s->mod[0]);
    float left  = .90f * *l + .23f * a + .11f * c;
    float right = .90f * *r + .23f * b + .11f * c;

    /* Two reads of the same tape, with repeats sent through a treble cut. */
    float late = s->echo[e];
    float early = s->echo[e < 15187u ? e + 7602u : e - 15187u];
    s->echo_mix += .001f * ((float)echo - s->echo_mix);
    s->dull += .31f * (centre * s->echo_mix + .42f * late - s->dull);
    s->echo[e] = s->dull;
    s->tape = e == 22788u ? 0u : e + 1u;
    left += .29f * early + .08f * late;
    right += .29f * late + .08f * early;

    /* Keep pedal bass out of the long decay. Predelay lets the dry attack speak. */
    float send = s->ensemble[(t - 1439u) & 2047u] + .23f * (late + early);
    s->low += .014f * (send - s->low);
    send -= s->low;
    float x = diffuse(s->diffuser[0], t, 251, send);
    float y = diffuse(s->diffuser[1], t, 397, send);
    x = diffuse(s->diffuser[2], t, 641, x);
    y = diffuse(s->diffuser[3], t, 829, y);

    /* Hadamard feedback. Two slightly moving paths break up stationary modes.
     * 0.323 * sqrt(8) < 1, including at the largest hall setting. */
    float z[8];
    z[0] = tap(s->line[0], t, 4095, 1789.0f + s->mod[2]);
    z[1] = tap(s->line[1], t, 4095, 2039.0f + s->mod[3]);
    z[2] = s->line[2][(t - 2333u) & 4095u];
    z[3] = s->line[3][(t - 2593u) & 4095u];
    z[4] = s->line[4][(t - 2857u) & 4095u];
    z[5] = s->line[5][(t - 3163u) & 4095u];
    z[6] = s->line[6][(t - 3511u) & 4095u];
    z[7] = s->line[7][(t - 3967u) & 4095u];
    float wet_l = z[0] - z[3] + z[4] - z[6];
    float wet_r = z[1] + z[2] - z[5] - z[7];
    /* Damp each line, then mix them: three rounds of sums and differences, written out. */
#define DAMP(i) float d##i = s->damping[i] += .56f * (z[i] - s->damping[i])
    DAMP(0); DAMP(1); DAMP(2); DAMP(3); DAMP(4); DAMP(5); DAMP(6); DAMP(7);
#undef DAMP
    float a0 = d0 + d1, a1 = d0 - d1, a2 = d2 + d3, a3 = d2 - d3;
    float a4 = d4 + d5, a5 = d4 - d5, a6 = d6 + d7, a7 = d6 - d7;
    float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
    float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
    float feedback = .273f + .050f * hall;
    uint32_t w = t & 4095u;
    x *= .245f;
    y *= .245f;
    s->line[0][w] = feedback * (b0 + b4) + x;
    s->line[1][w] = feedback * (b1 + b5) + y;
    s->line[2][w] = feedback * (b2 + b6) - x;
    s->line[3][w] = feedback * (b3 + b7) - y;
    s->line[4][w] = feedback * (b0 - b4) + x;
    s->line[5][w] = feedback * (b1 - b5) + y;
    s->line[6][w] = feedback * (b2 - b6) - x;
    s->line[7][w] = feedback * (b3 - b7) - y;
    float dry = 1.0f - .23f * hall;
    *l = dry * left + .86f * hall * wet_l;
    *r = dry * right + .86f * hall * wet_r;
}
