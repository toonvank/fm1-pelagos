/* SPDX-License-Identifier: GPL-3.0-only */
/* The clock, the chord book it turns, and the bass pulse it plays from the chord that sounds.
 * At the usual 87 beats a minute the tape echo (517 ms) is three sixteenths long. */
#pragma once

typedef struct {
    float wait, length;                                /* frames to the next step; frames in a step */
    uint32_t steps;                                    /* sixteenths since the clock started */
    uint8_t on, step, bar, page, back, fresh, turn_seen, jump_seen;
    uint32_t ticks_seen;
    float env, amp, vel, pan, hz, band, low;           /* the bass voice */
    uint32_t a, b, slow;
    const int16_t *table;
} Pulse;

/* A step is a chord tone (0..3, lowest first), an octave up (O), an accent (A) or a rest (R). */
enum { O = 4, A = 8, R = 255 };
static const uint8_t FIGURE_STEPS[FIGURES][16] = {
    {A|0, 0, O|0, 0,   2, 0, A|O|0, 0,   0, 0, O|0, O|1,   A|2, 0, O|0, 2},      /* rolling */
    {A|0, R, R, 0,     R, R, O|0, R,     A|0, R, R, 0,     R, R, 2, R},          /* heartbeat */
    {A|0, R, 1, R,     2, R, 3, R,       A|O|0, R, 3, R,   2, R, 1, R},          /* climbing */
    {A|0, R, O|0, O|0, 0, R, O|0, O|0,   A|2, R, O|2, O|2, 1, R, O|1, O|1},      /* gallop */
    {A|0, R, R, R,     0, R, R, R,       A|0, R, R, R,     0, R, 0, 0},          /* march */
    {A|0, O|0, 0, O|0, 0, O|0, A|0, O|0, 0, O|0, 0, O|0,   A|0, O|0, 2, O|2},    /* octaves */
    {A|O|3, R, O|2, R, O|1, R, O|0, R,   A|3, R, 2, R,     1, R, 0, R},          /* falling */
    {A|0, R, R, O|2,   R, R, O|3, R,     R, O|1, R, R,     O|0, R, R, O|2},      /* drops */
};

/* The chord's tones stacked inside one octave above a bass note between A1 and G#2. */
static int pulse_note(const Chord *c, uint32_t what)
{
    int tone[CHORD_MAX], root = 33 + (c->note[0] + 120 - 33) % 12;
    for (int i = 0; i < c->count; i++) {
        int t = (c->note[i] - c->note[0]) % 12, j = i;
        for (; j > 0 && tone[j - 1] > t; j--) tone[j] = tone[j - 1];
        tone[j] = t;
    }
    return root + tone[(int)(what & 3u) % c->count] + (what & O ? 12 : 0);
}

/* The chord that sounds now: a page of the book, or the one that PLAY kept. */
static void chord_now(Chord *c, const Pulse *u, const Player *p)
{
    if (!p->turning || !p->pages) {
        for (int i = 0; i < CHORD_MAX; i++) c->note[i] = p->chord[i];
        c->count = p->count;
        return;
    }
    *c = p->book[u->page % p->pages];
    for (int i = 0; i < c->count; i++) c->note[i] = (uint8_t)clampi(c->note[i] + p->turns[TRANSPOSE], 0, 127);
}

static void jump_page(Pulse *u, const Player *p)
{
    if (u->jump_seen == p->jump) return;
    u->jump_seen = p->jump;
    u->page = p->jump_to;
    u->bar = 0;
}

static void turn_page(Pulse *u, const Player *p, uint32_t luck)
{
    uint32_t n = p->pages;
    if (n < 2u) { u->page = 0; return; }
    if (p->turns[ORDER] == 2) { u->page = (uint8_t)((u->page + 1u + luck % (n - 1u)) % n); return; }
    if (p->turns[ORDER] == 1) {                        /* there and back; the ends sound once */
        if (u->page + 1u >= n) u->back = 1;
        if (!u->page) u->back = 0;
        u->page = (uint8_t)(u->back ? u->page - 1 : u->page + 1);
        return;
    }
    u->page = (uint8_t)((u->page + 1u) % n);
}

/* Move the clock on by STEP frames. Returns 1 when a step begins. */
static int tick(Pulse *u, const Player *p, uint32_t luck)
{
    int go = !p->halted && ((p->arp && p->count) || (p->turning && p->pages) || p->timed);
    u->length = p->follow ? p->sixteenth : 44100.0f * 15.0f / (float)p->pulse[TEMPO];
    if (!go) { u->on = 0; return 0; }
    if (!u->on || u->turn_seen != p->turn_serial) {
        u->turn_seen = p->turn_serial;
        u->on = u->fresh = 1;
        u->wait = 0.0f;
        u->step = 15;
        u->steps = ~0u;
        u->bar = u->page = u->back = 0;
        u->ticks_seen = p->ticks - 1u;
    }
    jump_page(u, p);
    if (p->follow && u->ticks_seen != p->ticks && !u->fresh) {
        /* Another machine's clock, six ticks a step. The main loop hands them over a few
         * milliseconds late and unevenly, so lean towards them; jump only when far away. */
        float here = (float)(u->steps & 15u) + 1.0f - u->wait / u->length;
        float off = (float)(p->ticks % 96u) * (1.0f / 6.0f) - here;
        if (off > 8.0f) off -= 16.0f;
        if (off < -8.0f) off += 16.0f;
        if (off > 1.5f || off < -1.5f) {
            u->steps = u->steps + (uint32_t)(int32_t)off;
            u->step = (uint8_t)(u->steps & 15u);
        } else u->wait -= off * u->length * .12f;
        u->ticks_seen = p->ticks;
    }
    u->wait -= (float)STEP;
    if (u->wait >= 0.0f) return 0;
    u->wait += u->length;
    if (u->wait < 0.0f) u->wait = 0.0f;
    u->steps++;
    u->step = (uint8_t)(u->steps & 15u);
    if (!u->step && !u->fresh && ++u->bar >= p->turns[BARS]) {
        u->bar = 0;
        if (p->turning) turn_page(u, p, luck);
    }
    u->fresh = 0;
    return 1;
}

static void render_pulse(Pulse *u, const Player *p, const Chord *c, int begins, float *l, float *r)
{
    int on = u->on && p->arp && c->count;
    float shine = (float)p->pulse[SHINE] * .01f;
    uint32_t what = on && begins ? FIGURE_STEPS[p->pulse[FIGURE]][u->step] : R;
    if (what != R) {
        int note = pulse_note(c, what);
        u->hz = pitch_hz[note];
        u->table = saw[note / 4];
        u->env = 1.0f;
        u->vel = what & A ? 1.0f : what & O ? .60f : .74f;
        u->pan = what & O ? (u->step & 2u ? .34f : -.34f) : 0.0f;
    }
    u->slow += (uint32_t)(.043f * (STEP * HZ_PHASE));  /* it opens and closes once in 23 seconds */
    if (u->env < .002f && u->amp < .0005f) return;
    u->env = follow(u->env, 0.0f, on ? 25.0f + u->length * .0189f : 60.0f);
    float was = u->amp;
    u->amp = follow(u->amp, u->env * u->vel * (float)p->pulse[LOUD] * .0082f, 2.6f);
    float d_amp = (u->amp - was) * (1.0f / STEP);
    float open = u->env * u->env * u->vel * (.72f + .28f * wave(sinus, u->slow));
    float cutoff = 95.0f + 1.4f * u->hz + open * (700.0f + 6400.0f * shine * shine);
    float g = cutoff * (3.14159265f / 44100.0f);
    float a1 = 1.0f / (1.0f + g * (g + .52f)), a2 = g * a1, a3 = g * a2;
    uint32_t da = (uint32_t)(u->hz * (HZ_PHASE * .9985f)), db = (uint32_t)(u->hz * (HZ_PHASE * 1.0015f));
    uint32_t a = u->a, b = u->b;
    float band = u->band, low = u->low, to_l = 1.0f - u->pan, to_r = 1.0f + u->pan;
    const float unit = 1.0f / (256.0f * 32768.0f);
    for (int j = 0; j < STEP; j++) {
        a += da; b += db;
        float error = unit * (float)(168 * read_wave(u->table, a) + 132 * read_wave(u->table, b)) - low;
        float bp = a1 * band + a2 * error, lp = low + a2 * band + a3 * error;
        band = 2.0f * bp - band;
        low = 2.0f * lp - low;
        was += d_amp;
        float x = was * (lp + unit * (float)(40 * read_wave(sinus, a)));
        l[j] += x * to_l;
        r[j] += x * to_r;
    }
    u->a = a; u->b = b; u->band = band; u->low = low;
}
