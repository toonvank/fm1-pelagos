/* SPDX-License-Identifier: GPL-3.0-only */
/* One input state shared by the panel, USB and the MIDI jack. The audio
 * interrupt gets a complete copy. Held keys keep their pitch and timbre. */
#pragma once
#include <stdint.h>

enum { SUN, HORN, GLASS, SILK, CHOIR, NIGHT, DUST, DRUM, PATCHES };
enum { STRINGS, BOTH, VOICES, SECTIONS };
enum { SWELL, TONE, BED, HALL, KNOBS };
enum { TEMPO, SHINE, LOUD, FIGURE, FIGURES = 4, SLOWEST = 40, FASTEST = 180 };   /* the pulse: hold ARP */
enum { BARS, ORDER, TRANSPOSE };                            /* the chord book: hold SEQ */
enum { AIR, STORM };                                        /* the weather: hold GLO */
enum { ALONE };                                             /* playing by itself: hold PLAY */
enum { LIVE_COUNT = 8, CHORD_MAX = 4, BOOK_MAX = 8, MIDI_BASE = 27 };

typedef struct {
    uint32_t serial;
    uint8_t id, note, velocity, patch, touch, down, active;
} Key;

typedef struct { uint8_t note[CHORD_MAX], count; } Chord;

typedef struct {
    Key key[LIVE_COUNT];
    uint32_t serial;
    int32_t knob[KNOBS], pulse[KNOBS], bend, ribbon, octave;
    uint8_t patch, section, echo, sustain, pedal, wheel, pressure;
    uint8_t chord[CHORD_MAX], count, boom, arp;
    Chord book[BOOK_MAX];
    int32_t turns[KNOBS], air[KNOBS], own[KNOBS];
    uint8_t pages, turning, turn_serial;   /* the book: chords in it, whether it plays, a start counter */
    uint8_t weather, place;                /* on or off, and the picture it belongs to */
    uint8_t follow, halted;                /* another machine's clock, and whether it has stopped us */
    uint32_t ticks;                        /* that clock: 24 a beat, from its start */
    float sixteenth;                       /* the length of a step by that clock, in frames */
} Player;

static const Player initial = { .knob = {62, 54, 60, 72}, .pulse = {87, 48, 60, 0},
                                .turns = {2, 0, 0}, .air = {45, 40}, .own = {50}, .sixteenth = 7600.0f, .section = BOTH, .echo = 1 };

static int clampi(int n, int lo, int hi) { return n < lo ? lo : n > hi ? hi : n; }

static void release_pedal(Player *p)
{
    if (!p->sustain && !p->pedal)
        for (int i = 0; i < LIVE_COUNT; i++)
            if (!p->key[i].down) p->key[i].active = 0;
}

static void key_change(Player *p, uint8_t id, uint8_t note, uint8_t velocity)
{
    Key *pick = p->key;
    for (int i = 0; i < LIVE_COUNT; i++) {
        Key *k = &p->key[i];
        if (k->id == id && k->active) {
            if (!velocity) {
                k->down = k->touch = 0;
                k->active = p->sustain || p->pedal;
                return;
            }
            pick = k;
            break;
        }
        /* Prefer an old tail, then a sustained note, then the oldest finger. */
        int rank = k->active + k->down, best = pick->active + pick->down;
        if (rank < best || (rank == best && p->serial - k->serial > p->serial - pick->serial))
            pick = k;
    }
    if (velocity) {
        p->serial++;
        if (!p->serial) p->serial++;
        *pick = (Key){p->serial, id, note, velocity, p->patch, 0, 1, 1};
    }
}

static void touch_key(Player *p, uint8_t id, uint8_t value)
{
    for (int i = 0; i < LIVE_COUNT; i++)
        if (p->key[i].down && p->key[i].id == id) p->key[i].touch = value;
}

/* PLAY takes the four lowest distinct pitches still under the fingers.
 * The backing has its own voices, also when the live patch is monophonic. */
static void catch_chord(Player *p)
{
    p->count = 0;
    int last = -1;
    while (p->count < CHORD_MAX) {
        int next = 128;
        for (int i = 0; i < LIVE_COUNT; i++) {
            const Key *k = &p->key[i];
            if (k->down && k->note > last && k->note < next) next = k->note;
        }
        if (next == 128) break;
        p->chord[p->count++] = (uint8_t)next;
        last = next;
    }
}

/* SEQ with keys held puts them on the next page. Returns the page number, 0 if it is full or empty. */
static int write_page(Player *p)
{
    if (p->pages >= BOOK_MAX) return 0;
    catch_chord(p);
    if (!p->count) return 0;
    Chord *c = &p->book[p->pages];
    for (int i = 0; i < CHORD_MAX; i++) c->note[i] = p->chord[i];
    c->count = p->count;
    return ++p->pages;
}

static void player_midi(Player *p, uint8_t st, uint8_t a, uint8_t b)
{
    uint8_t id = MIDI_BASE + a;
    switch (st & 0xf0u) {
    case 0x80: key_change(p, id, a, 0); break;
    case 0x90: key_change(p, id, a, b); break;
    case 0xa0: touch_key(p, id, b); break;
    case 0xb0:
        switch (a) {
        case 1: p->wheel = b; break;
        case 11: p->knob[SWELL] = (b * 100 + 63) / 127; break;
        case 64: p->pedal = b >= 64; release_pedal(p); break;
        case 74: p->knob[TONE] = (b * 100 + 63) / 127; break;
        case 91: p->knob[HALL] = (b * 100 + 63) / 127; break;
        case 120: case 123:
            for (int i = 0; i < LIVE_COUNT; i++) p->key[i].active = p->key[i].down = 0;
            p->turning = 0;
            p->count = p->sustain = p->pedal = p->wheel = p->pressure = 0;
            p->ribbon = p->bend = 0;
            break;
        }
        break;
    case 0xc0: if (a < PATCHES) p->patch = a; break;
    case 0xd0: p->pressure = a; break;
    case 0xe0: p->bend = (a | b << 7) - 8192; break;
    }
}
