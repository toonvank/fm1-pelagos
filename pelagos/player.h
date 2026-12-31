/* SPDX-License-Identifier: GPL-3.0-only */
/* One input state shared by the panel, USB and the MIDI jack. The audio
 * interrupt gets a complete copy. Held keys keep their pitch and timbre. */
#pragma once
#include <stdint.h>

enum { SUN, HORN, GLASS, SILK, CHOIR, NIGHT, DUST, DRUM, REED, VOICE, WORLD, BELL, PATCHES };
enum { STRINGS, BOTH, VOICES, SECTIONS };
enum { SWELL, TONE, BED, HALL, KNOBS };
enum { TEMPO, SHINE, LOUD, FIGURE, FIGURES = 8, SLOWEST = 40, FASTEST = 180 };   /* the pulse: hold ARP */
enum { BARS, ORDER, TRANSPOSE, READY, READIES = 12 };       /* the chord book: hold SEQ. READY: one that is made already */
enum { AIR, STORM };                                        /* the weather: hold GLO */
enum { ALONE, KIND, KINDS = 12 };                           /* playing by itself, and the chords for one finger: hold PLAY */
enum { TONIC, MODE, GUIDE, MODES = 24, SHOWN = 1, FITTED }; /* the scale: hold SEL. The guide lights it, or makes every key fit */
enum { ECHO, TIME, REPEATS, TIMES = 6 };                    /* the tape echo: hold FX */
enum { ATTACK, RELEASE };                                   /* hold ENV */
enum { DEPTH, SPEED, DRIFT };                               /* vibrato, and how far it wanders: hold LFO */
enum { LIVE_COUNT = 10, CHORD_MAX = 4, BOOK_MAX = 8 };
/* Who holds a key: the panel 0..26, MIDI from 27, the take from 160, and 254 and 255 when left alone. */
enum { MIDI_BASE = 27, TAKE_ID = 160, GHOST = 254 };

typedef struct {
    uint32_t serial;
    uint8_t id, note, velocity, patch, touch, down, active, loud;       /* loud: 100, or the level of the take */
} Key;

typedef struct { uint8_t note[CHORD_MAX], count; } Chord;

typedef struct {
    Key key[LIVE_COUNT];
    uint32_t serial;
    int32_t knob[KNOBS], pulse[KNOBS], bend, ribbon, octave;
    uint8_t patch, section, echo, sustain, pedal, wheel, pressure;
    uint8_t chord[CHORD_MAX], count, boom, arp;
    Chord book[BOOK_MAX];
    int32_t turns[KNOBS], air[KNOBS], own[KNOBS], scale[KNOBS], fx[KNOBS], env[KNOBS], lfo[KNOBS];
    uint8_t pages, turning, turn_serial;   /* the book: chords in it, whether it plays, a start counter */
    uint8_t weather, place;                /* on or off, and the picture it belongs to */
    uint8_t follow, halted;                /* another machine's clock, and whether it has stopped us */
    uint8_t timed, silenced;               /* the take needs the clock; counts MIDI's "all notes off" */
    uint8_t jump, jump_to, strike;         /* counts jumps in the book, and where to; the key that called the boom */
    uint32_t ticks;                        /* that clock: 24 a beat, from its start */
    float sixteenth;                       /* the length of a step by that clock, in frames */
} Player;

static const Player initial = { .knob = {62, 54, 60, 72}, .pulse = {87, 48, 60, 0},
                                .turns = {2, 0, 0}, .air = {45, 40}, .own = {50}, .fx = {50, 2, 40}, .env = {50, 50}, .lfo = {0, 50, 30}, .strike = 13, .sixteenth = 7600.0f, .section = BOTH, .echo = 1 };

static int clampi(int n, int lo, int hi) { return n < lo ? lo : n > hi ? hi : n; }
static int by_hand(const Key *k) { return k->id < TAKE_ID; }
static int by_take(const Key *k) { return k->id >= TAKE_ID && k->id < GHOST; }
/* Two filtered ranks take the most time of all: eight of these at once. */
enum { HEAVY = 8 };
static int heavy(int patch) { return patch == SUN || patch == NIGHT || patch == WORLD; }
static int one_voice(int patch) { return patch == HORN || patch == REED || patch == VOICE; }

static void release_pedal(Player *p)
{
    if (!p->sustain && !p->pedal)
        for (int i = 0; i < LIVE_COUNT; i++)
            if (!p->key[i].down) p->key[i].active = 0;
}

static void key_start(Player *p, uint8_t id, uint8_t note, uint8_t velocity, uint8_t patch)
{
    int take = id >= TAKE_ID && id < GHOST, best = 9, crowd = 0;
    for (int i = 0; i < LIVE_COUNT; i++) crowd += p->key[i].active && heavy(p->key[i].patch);
    crowd = crowd >= HEAVY && heavy(patch);
    Key *pick = 0;
    for (int i = 0; i < LIVE_COUNT; i++) {
        Key *k = &p->key[i];
        if (k->id == id && k->active) {
            if (!velocity) {
                k->down = k->touch = 0;
                k->active = !take && (p->sustain || p->pedal);
                return;
            }
            pick = k;
            break;
        }
        if (crowd && !(k->active && heavy(k->patch))) continue;
        if (take && k->down && !by_take(k)) continue;  /* the take never cuts off what somebody plays */
        /* Prefer an old tail, then a sustained note, then one of the take, then the oldest finger. */
        int rank = k->active + k->down + (k->down && !by_take(k));
        if (!pick || rank < best || (rank == best && p->serial - k->serial > p->serial - pick->serial)) {
            pick = k;
            best = rank;
        }
    }
    if (velocity && pick) {
        p->serial++;
        if (!p->serial) p->serial++;
        *pick = (Key){p->serial, id, note, velocity, patch, 0, 1, 1, 100};
    }
}
static void key_change(Player *p, uint8_t id, uint8_t note, uint8_t velocity) { key_start(p, id, note, velocity, p->patch); }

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
            if (k->down && by_hand(k) && k->note > last && k->note < next) next = k->note;
        }
        if (next == 128) break;
        p->chord[p->count++] = (uint8_t)next;
        last = next;
    }
}

/* Which of the twelve a pitch is, also far below zero: a phrase turned upside down can get there. */
static uint32_t class_of(int note) { return (uint32_t)((note % 12 + 12) % 12); }

/* The pitch nearest to NOTE among these pitch classes, a bit each. */
static int nearest(int note, uint32_t classes)
{
    for (int d = 0; d < 7; d++) {
        if (classes >> class_of(note - d) & 1u) return note - d;
        if (classes >> class_of(note + d) & 1u) return note + d;
    }
    return note;
}

/* The chord that is kept goes on the next page. Returns the page number, 0 if the book is full or
 * there is no chord. */
static int add_page(Player *p)
{
    if (p->pages >= BOOK_MAX || !p->count) return 0;
    Chord *c = &p->book[p->pages];
    for (int i = 0; i < CHORD_MAX; i++) c->note[i] = p->chord[i];
    c->count = p->count;
    return ++p->pages;
}

/* SEQ with keys held puts them on the next page. */
static int write_page(Player *p)
{
    if (p->pages >= BOOK_MAX) return 0;
    catch_chord(p);
    return add_page(p);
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
            p->silenced++;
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

#include "harmony.h"
