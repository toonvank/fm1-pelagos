/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sound.h"
#include "alone.h"
#include "take.h"

static Player p;
static Synth synth;
static Space room;
static int32_t buffer[512];

static void reset(void)
{
    p = initial;
    synth_init(&synth);
    memset(&room, 0, sizeof room);
}

static int block(void)
{
    render(&synth, &room, &p, buffer, 256);
    int peak = 0;
    for (int i = 0; i < 512; i++) {
        assert(buffer[i] >= -32000 && buffer[i] <= 32000);
        if (abs(buffer[i]) > peak) peak = abs(buffer[i]);
    }
    return peak;
}

static void test_play(void)
{
    reset();
    assert(!block());
    key_change(&p, 0, 53, 80);
    assert(block());
    p.octave = 2;
    p.patch = GLASS;
    key_change(&p, 0, 77, 0);
    assert(!p.key[0].active);
    block();
    assert(!synth.live[0].gate && synth.live[0].key.note == 53);
    player_midi(&p, 0x90, 67, 93);
    player_midi(&p, 0xb0, 64, 127);
    player_midi(&p, 0x90, 67, 0);
    assert(p.key[1].active && !p.key[1].down);
    player_midi(&p, 0x90, 69, 82);
    player_midi(&p, 0xa0, 69, 100);
    assert(p.key[2].touch == 100);
    key_change(&p, 7, 69, 74);
    key_change(&p, 2, 55, 74);
    catch_chord(&p);
    assert(p.count == 2 && p.chord[0] == 55 && p.chord[1] == 69);
    player_midi(&p, 0xb0, 64, 0);
    assert(!p.key[1].active);
    key_change(&p, 2, 55, 0);
    key_change(&p, 7, 69, 0);
    player_midi(&p, 0x80, 69, 0);
    for (int i = 0; i < 850; i++) block();
    assert(block() > 500);
    p.patch = HORN;
    key_change(&p, 8, 61, 90);
    for (int i = 0; i < 66; i++) block();
    key_change(&p, 12, 65, 110);
    block();
    assert(synth.solo[0].pitch > 61.0f && synth.solo[0].pitch < 65.0f && synth.solo[0].amp > .90f);
    key_change(&p, 12, 65, 0);
    block();
    assert(synth.solo[0].key.note == 61);
    key_change(&p, 8, 61, 0);
    catch_chord(&p);
    assert(!p.count);
    for (int i = 0; i < 1800; i++) block();
    assert(block() < 5);
    puts("PASS  releases, sustain, chord capture, per-key pressure, horn legato and decay");
}

static void test_boom(void)
{
    reset();
    p.boom++;
    int peak = 0;
    for (int i = 0; i < 40; i++) { int now = block(); if (now > peak) peak = now; }
    assert(peak > 9000 && peak < 24000);
    for (int i = 0; i < 2600; i++) block();
    assert(block() < 5);
    puts("PASS  the boom hits once and dies away");
}

static const Chord AM = {{57, 60, 64, 69}, 4}, DM = {{50, 57, 62, 65}, 4}, GG = {{55, 59, 62, 67}, 4};

static void keep(Chord c)
{
    memcpy(p.chord, c.note, CHORD_MAX);
    p.count = c.count;
}

static void test_pulse(void)
{
    reset();
    p.arp = 1;
    assert(!block());                          /* it needs a kept chord */
    keep(AM);
    p.knob[BED] = 0;
    assert(pulse_note(&AM, 0) == 33 && pulse_note(&AM, 1) == 33 && pulse_note(&AM, 3) == 40 && pulse_note(&AM, O | 3) == 52);
    int steps = 0, was = 255;
    for (int i = 0; i < 1723; i++) {           /* ten seconds */
        block();
        if (synth.pulse.step != was) { steps++; was = synth.pulse.step; }
    }
    assert(steps == 58 || steps == 59);        /* 87 a minute, in sixteenths */
    for (int f = 0; f < FIGURES; f++) {
        int peak = 0;
        p.pulse[FIGURE] = f;
        for (int i = 0; i < 480; i++) { int now = block(); if (now > peak) peak = now; }
        assert(peak > 2500 && peak < 20000);
    }
    p.count = 0;
    for (int i = 0; i < 2600; i++) block();
    assert(block() < 5);
    puts("PASS  the pulse follows the chord, keeps time and stops with it");
}

/* The pages in the order they come, one bar each at 180 a minute. */
static void pages(char *out, int n)
{
    int was = -1;
    p.turn_serial++;
    p.turning = 1;
    while (n) {
        uint32_t steps = synth.pulse.steps;
        block();
        if (synth.pulse.on && !synth.pulse.step && (steps != synth.pulse.steps || was < 0)) {
            was = synth.pulse.page;
            assert(synth.now.note[0] == p.book[was].note[0] + p.turns[TRANSPOSE]);
            *out++ = (char)('1' + was);
            n--;
        }
    }
    *out = 0;
}

static void test_book(void)
{
    char seen[40];
    reset();
    assert(!write_page(&p));                   /* no keys held: nothing to write */
    const Chord *chord[] = {&AM, &DM, &GG};
    for (int c = 0; c < 3; c++) {
        for (int i = 0; i < 4; i++) key_change(&p, (uint8_t)i, chord[c]->note[i], 80);
        assert(write_page(&p) == c + 1);
        for (int i = 0; i < 4; i++) key_change(&p, (uint8_t)i, chord[c]->note[i], 0);
    }
    assert(p.pages == 3 && p.book[1].count == 4 && p.book[1].note[0] == 50);
    p.pulse[TEMPO] = 180;
    p.turns[BARS] = 1;
    pages(seen, 7);
    assert(!strcmp(seen, "1231231"));
    p.turns[ORDER] = 1;
    p.turns[TRANSPOSE] = -5;
    pages(seen, 9);
    assert(!strcmp(seen, "123212321"));
    p.turns[ORDER] = 2;
    pages(seen, 30);
    for (int i = 1; i < 30; i++) assert(seen[i] != seen[i - 1]);
    p.turns[ORDER] = p.turns[TRANSPOSE] = 0;
    p.turns[BARS] = 2;
    p.turn_serial++;
    int bars = 0, turned = 0;                  /* two bars a page, and the strings change with it */
    for (uint32_t was = 0; bars < 4; was = synth.pulse.steps) {
        block();
        if (synth.pulse.steps != was && !synth.pulse.step) bars++;
        if (bars == 3 && !turned++) assert(synth.now.note[0] == 50);
    }
    p.turning = 0;
    p.count = 0;
    block();
    assert(!synth.now.count && !synth.pulse.on);
    puts("PASS  the chord book: pages, three orders, bars, transposing");
}

/* Another machine's clock at `beats` a minute, handed over late and unevenly. */
static float follow_clock(float beats, int seconds)
{
    float per = 44100.0f * 60.0f / (beats * 24.0f), next = 0.0f, worst = 0.0f;
    uint32_t dice = 1, sent = 0;
    p.follow = 1;
    p.sixteenth = per * 6.0f;
    p.ticks = ~0u;
    p.turn_serial++;
    for (int i = 0; i < seconds * 172; i++) {
        float now = (float)i * 256.0f;
        dice = dice * 1664525u + 1013904223u;
        while (next + (float)(dice >> 24) * 1.4f < now) { p.ticks++; sent++; next += per; }
        block();
        if (i > 6 * 172) {
            float here = (float)synth.pulse.steps + 1.0f - synth.pulse.wait / synth.pulse.length;
            float off = (now + 256.0f) / (per * 6.0f) - here;
            while (off > 8.0f) off -= 16.0f;
            while (off < -8.0f) off += 16.0f;
            if (off < 0.0f) off = -off;
            if (off > worst) worst = off;
        }
    }
    assert(sent > 100);
    return worst * per * 6.0f / 44.1f;         /* ms */
}

static void test_clock(void)
{
    reset();
    keep(AM);
    p.arp = 1;
    float slow = follow_clock(63.0f, 20), fast = follow_clock(140.0f, 20);
    assert(slow < 16.0f && fast < 16.0f);
    p.halted = 1;
    block();
    assert(!synth.pulse.on);
    printf("PASS  follows an uneven MIDI clock, within %.0f and %.0f ms at 63 and 140 a minute\n", (double)slow, (double)fast);
}

/* Five notes are played; then it is left alone for two minutes with one chord, and with the pulse. */
static void test_alone(void)
{
    static const uint8_t TUNE[5] = {69, 72, 71, 67, 64};
    for (int round = 0; round < 3; round++) {
        int pulse = round == 1;
        reset();
        if (round == 2) p.scale[TONIC] = 9, p.scale[MODE] = 9, p.scale[GUIDE] = SHOWN;      /* A minor pentatonic: the B of the tune has to go */
        Alone h = {.seed = 7};
        uint32_t ms = 1000, serial;
        for (int i = 0; i < 3; i++) key_change(&p, (uint8_t)i, AM.note[i], 70);
        remember(&h, &p, ms);
        assert(h.count == 1 && h.heard[0].note == 64);         /* a chord counts as its top note ... */
        keep(AM);
        forget_chord(&h);
        assert(!h.count);                                      /* ... and as nothing once PLAY takes it */
        for (int i = 0; i < 3; i++) key_change(&p, (uint8_t)i, AM.note[i], 0);
        for (int i = 0; i < 5; i++) {
            key_change(&p, 9, TUNE[i], 90);
            for (int t = 0; t < 400; t += 8, ms += 8) {
                if (t == 200) touch_key(&p, 9, 100);
                if (t == 320) key_change(&p, 9, TUNE[i], 0);
                remember(&h, &p, ms);
            }
        }
        assert(h.count == 5 && h.heard[4].note == 64 && h.heard[3].press == 100);
        assert(h.heard[2].gap == 400 && h.heard[2].length > 300 && h.heard[2].length < 330);
        p.arp = (uint8_t)pulse;
        p.own[ALONE] = 50;
        int notes = 0, on_chord = 0, ends = 0, was = 0;
        serial = p.serial;
        for (int i = 0; i < 120 * 172; i++, ms = 5000u + (uint32_t)i * 256u * 10u / 441u) {
            block();
            play_alone(&h, &p, &synth.now, synth.pulse.steps, synth.pulse.on ? synth.pulse.length / 44.1f : 0.0f, ms);
            remember(&h, &p, ms);
            if (p.serial == serial) continue;
            assert(p.serial == serial + 1u);
            serial = p.serial;
            int note = 0;
            for (int k = 0; k < LIVE_COUNT; k++) if (p.key[k].serial == serial) note = p.key[k].note;
            assert(note >= 48 && note <= 96 && note % 12 != 1 && note % 12 != 3 && note % 12 != 6);
            if (round == 2) assert(fits(&p, note));
            if (pulse) assert(synth.pulse.wait > synth.pulse.length * .7f);        /* on a sixteenth */
            if (!h.size) { ends++; on_chord += note % 12 == 9 || note % 12 == 0 || note % 12 == 4; }
            notes++;
            was = note;
        }
        assert(was && ends > 8 && ends < 40 && notes > 3 * ends && on_chord == ends);
        assert(h.count == 5);                                  /* it does not learn from itself */
        stop_alone(&h, &p);
        for (int k = 0; k < LIVE_COUNT; k++) assert(!p.key[k].down);
        printf("PASS  left alone it plays on%s: %d notes in %d phrases, each ending on the chord\n",
               round == 2 ? " inside the scale" : pulse ? " in time" : "", notes, ends);
    }
}

/* ---- the take: the main loop's part, one pass for each block of sound */
static Take take;
static uint32_t now_ms, passes;
typedef struct { uint32_t ms; int32_t clock; uint8_t note, patch; } Event;
static Event event[400];
static int events;

static int32_t clock_units(void)
{
    const Pulse *u = &synth.pulse;
    if (!u->on || u->steps == ~0u) return -1;
    return (int32_t)(u->steps * UNITS) + clampi((int)((1.0f - u->wait / u->length) * (float)UNITS), 0, UNITS - 1);
}

static void pass(void)
{
    block();
    now_ms = 5000u + (uint32_t)((double)++passes * 256.0 / 44.1);
    uint32_t serial = p.serial;
    int32_t clock = clock_units();
    take_pass(&take, &p, &synth.now, clock, now_ms);
    for (int k = 0; k < LIVE_COUNT; k++)
        if (p.key[k].serial > serial && by_take(&p.key[k]) && events < 400)
            event[events++] = (Event){now_ms, clock, p.key[k].note, p.key[k].patch};
}
static void wait_ms(uint32_t ms) { for (uint32_t end = now_ms + ms; now_ms < end; ) pass(); }
static void tap_rec(void) { assert(take_rec(&take, &p, clock_units(), now_ms)); }
static void hit(int id, int note, uint32_t length, int press)
{
    key_change(&p, (uint8_t)id, (uint8_t)note, 90);
    for (uint32_t began = now_ms; now_ms - began < length; pass())
        touch_key(&p, (uint8_t)id, (uint8_t)(press * (int)(now_ms - began) / (int)length));
    key_change(&p, (uint8_t)id, (uint8_t)note, 0);
}
static void fresh_take(void)
{
    reset();
    take_empty(&take);
    take = (Take){.knob = {100, 1}, .silenced = p.silenced};
    now_ms = 5000;
    passes = 0;
    events = 0;
    pass();
}

static void test_take(void)
{
    /* without a clock: any length, and it comes back as it was played */
    fresh_take();
    tap_rec();
    wait_ms(700);                              /* it waits for the first note */
    uint32_t began = now_ms;
    hit(3, 62, 400, 0); wait_ms(130); hit(4, 69, 1500, 110); hit(5, 67, 300, 0); wait_ms(500);
    uint32_t length = now_ms - began;
    tap_rec();
    assert(take.layers == 1 && take.count == 3 && !take.timed);
    wait_ms(3 * length - 100);
    assert(events == 9);
    static const uint8_t TUNE[3] = {62, 69, 67};
    static const uint32_t WHEN[3] = {0, 530, 2030};
    for (int i = 0; i < 9; i++) {
        int off = (int)(event[i].ms - began - (uint32_t)(i / 3 + 1) * length - WHEN[i % 3]);
        assert(event[i].note == TUNE[i % 3] && off > -12 && off < 26);
    }
    while (events < 11) pass();                /* the long note, half way: its pressure swells as before */
    wait_ms(750);
    int touch = 0;
    for (int k = 0; k < LIVE_COUNT; k++) if (by_take(&p.key[k]) && p.key[k].down) touch = p.key[k].touch;
    assert(touch > 45 && touch < 66);
    /* what is in the flash is the same take */
    static Packed packed;
    static Take back;
    take_pack(&take, &packed);
    assert(sizeof packed == 712 && take_unpack(&back, &packed) && back.count == 3 && back.length == take.length);
    for (int i = 0; i < 3; i++) {
        const TakeNote *a = &take.note[i], *b = &back.note[i];
        assert(a->at == b->at && a->note == b->note && a->length == b->length && abs(a->velocity - b->velocity) < 4);
        for (int age = 0; age < a->length; age += 9) assert(abs(pressed_then(a, age) - pressed_then(b, age)) < 20);
    }
    /* rests, plays, and goes */
    take.resting = 1;
    pass();
    for (int k = 0; k < LIVE_COUNT; k++) assert(!p.key[k].down);
    events = 0;
    wait_ms(4000);
    assert(!events);
    take_erase(&take, &p);
    assert(!take.count && !take.layers);
    puts("PASS  a take repeats with its timing and its pressure, and fits in the flash");

    /* by the clock: whole bars, a tempo that changes, chords that change */
    fresh_take();
    static const Chord *BOOK[2] = {&AM, &DM};
    for (int c = 0; c < 2; c++) p.book[c] = *BOOK[c];
    p.pages = 2;
    p.turning = 1;
    p.turns[BARS] = 2;
    while (clock_units() < 0) pass();
    tap_rec();
    while (clock_units() < 8) pass();
    hit(1, 69, 400, 60); while (clock_units() < 4 * UNITS) pass();
    hit(2, 71, 300, 0); while (clock_units() < 8 * UNITS) pass();
    hit(3, 72, 900, 90); while (clock_units() < 20 * UNITS) pass();
    hit(4, 76, 700, 90); while (clock_units() < 33 * UNITS) pass();
    tap_rec();                                 /* a little late: still two bars */
    assert(take.timed && take.length == 2 * BAR && take.count == 4);
    static const uint8_t OVER_A[4] = {69, 71, 72, 76}, OVER_D[4] = {74, 76, 77, 81};
    static const int AT[4] = {0, 4, 8, 20};
    for (int round = 1; round < 7; round++) {
        if (round == 3) p.pulse[TEMPO] = 132;
        events = 0;
        while (clock_units() < (round + 1) * 2 * BAR - 4) pass();
        assert(events >= 3 && events <= 4);
        for (int i = 4 - events, e = 0; e < events; i++, e++) {
            int late = event[e].clock - round * 2 * BAR - AT[i] * UNITS;
            if (event[e].note != (round & 1 ? OVER_D : OVER_A)[i]) printf("round %d note %d: %d at %d (late %d) harmony %x was %x\n", round, i, event[e].note, event[e].clock, late, take.chord, take.harmony[take.note[i].on]), fflush(stdout);
            assert(event[e].note == (round & 1 ? OVER_D : OVER_A)[i]);
            assert(late >= 0 && late < 12 + (round == 1 && !e ? 40 : 0));
        }
    }
    p.turns[TRANSPOSE] = 3;                    /* the whole book three semitones up: the tune too */
    events = 0;
    while (clock_units() < 8 * 2 * BAR - 4) pass();
    for (int e = 0; e < events; e++) assert(event[e].note == OVER_D[e] + 3);
    take.knob[TAKE_FOLLOWS] = 0;
    events = 0;
    while (clock_units() < 9 * 2 * BAR - 4) pass();
    for (int e = 0; e < events; e++) assert(event[e].note == OVER_A[e]);
    take.knob[TAKE_FOLLOWS] = 1;
    p.turns[TRANSPOSE] = 0;
    puts("PASS  by the clock it keeps whole bars, follows the tempo and moves with the chords");

    /* a layer with another sound; layers can be silent; the hands always win */
    p.patch = REED;
    tap_rec();
    hit(6, 81, 500, 100); wait_ms(200); hit(7, 79, 500, 0);
    tap_rec();
    assert(take.layers == 2 && take.count == 6);
    wait_ms(4000);
    int reeds = 0, others = 0;
    events = 0;
    wait_ms(8000);
    for (int e = 0; e < events; e++) if (event[e].patch == REED) reeds++; else others++;
    assert(reeds >= 3 && others >= 6);
    take.muted = 1;
    pass();
    events = 0;
    wait_ms(6000);
    assert(events);
    for (int e = 0; e < events; e++) assert(event[e].patch == REED);
    take.muted = 0;
    p.patch = SILK;
    for (int i = 0; i < LIVE_COUNT; i++) key_change(&p, (uint8_t)(10 + i), (uint8_t)(48 + 2 * i), 80);
    events = 0;
    wait_ms(6000);
    int mine = 0;
    for (int k = 0; k < LIVE_COUNT; k++) mine += p.key[k].down && by_hand(&p.key[k]);
    assert(mine == LIVE_COUNT && !events);     /* ten fingers, ten voices */
    for (int i = 0; i < LIVE_COUNT; i++) key_change(&p, (uint8_t)(10 + i), (uint8_t)(48 + 2 * i), 0);
    take_erase(&take, &p);
    assert(take.layers == 1 && take.count == 4);
    p.turning = 0;                             /* the clock goes on for the take alone */
    wait_ms(1000);
    assert(synth.pulse.on);
    catch_chord(&p);
    assert(!p.count);                          /* PLAY never keeps what the take plays */
    player_midi(&p, 0xb0, 123, 0);
    wait_ms(100);
    assert(take.resting && !synth.pulse.on);
    puts("PASS  layers with their own sounds, silent layers, and the hands come first");

    fresh_take();                              /* too many notes: it closes by itself and plays */
    tap_rec();
    for (int i = 0; i < 90 && !take.layers; i++) hit(i & 7, 60 + i % 12, 60, 0);
    assert(take.layers == 1 && take.count == TAKE_NOTES && take.full);
    puts("PASS  a full take closes itself");
}

/* A chord for one finger, on every key */
/* ---- the scale, the chords of one finger, and their names */
static const char *named(const uint8_t *notes, int count)
{
    static char name[40];
    Chord c = {.count = (uint8_t)count};
    memcpy(c.note, notes, (size_t)count);
    chord_name(&p, &c, name, sizeof name);
    return name;
}
static const char *found(int note)
{
    find_chord(&p, note);
    return named(p.chord, p.count);
}
static int fits_chords(int above, int mode) { return (int)(SCALES[mode].chords >> (above + 120) % 12 & 1u); }
static void in_key(int tonic, int mode, int kind)
{
    p.scale[TONIC] = tonic;
    p.scale[MODE] = mode;
    p.own[KIND] = kind;
}

static void test_finder(void)
{
    /* The ladders once more, as their steps: what is in harmony.h has to say the same. */
    static const int8_t STEPS[MODES][9] = {
        {0, 2, 4, 5, 7, 9, 11, -1}, {0, 2, 3, 5, 7, 8, 10, -1}, {0, 2, 3, 5, 7, 9, 10, -1}, {0, 1, 3, 5, 7, 8, 10, -1},
        {0, 2, 4, 6, 7, 9, 11, -1}, {0, 2, 4, 5, 7, 9, 10, -1}, {0, 2, 3, 5, 7, 8, 11, -1}, {0, 2, 3, 5, 7, 9, 11, -1},
        {0, 2, 4, 7, 9, -1}, {0, 3, 5, 7, 10, -1}, {0, 3, 5, 6, 7, 10, -1}, {0, 1, 4, 5, 7, 8, 10, -1},
        {0, 1, 4, 5, 7, 8, 11, -1}, {0, 2, 3, 6, 7, 8, 11, -1}, {0, 2, 3, 7, 8, -1}, {0, 2, 4, 6, 8, 10, -1},
        {0, 1, 3, 5, 6, 8, 10, -1}, {0, 2, 4, 5, 7, 8, 11, -1}, {0, 2, 4, 6, 7, 9, 10, -1}, {0, 2, 3, 6, 7, 9, 10, -1},
        {0, 2, 3, 5, 6, 8, 9, 11, -1}, {0, 2, 5, 7, 10, -1}, {0, 1, 5, 7, 10, -1}, {0, 1, 3, 7, 8, -1}};
    static const char *const CALLED[MODES] = {"major", "minor", "dorian", "phrygian", "lydian", "mixolydian", "harmonic minor", "melodic minor",
        "pentatonic", "minor pentatonic", "blues", "spanish", "byzantine", "hungarian minor", "japanese", "whole tone",      /* these 16 are in setups */
        "locrian", "harmonic major", "acoustic", "romanian minor", "diminished", "egyptian", "insen", "pelog"};
    char name[40];
    reset();
    for (int mode = 0; mode < MODES; mode++) {
        uint32_t tones = 0;
        for (int i = 0; STEPS[mode][i] >= 0; i++) tones |= 1u << STEPS[mode][i];
        assert(tones == SCALES[mode].tones && (SCALES[mode].chords & tones) == (mode == 10 ? tones & ~0x40u : tones));
        assert(!strcmp(SCALES[mode].name, CALLED[mode]));
        for (int other = 0; other < mode; other++) assert(SCALES[other].tones != tones);
    }
    /* as it comes, in C major: the white keys have the chords of the key, the black ones a major chord */
    static const char *const WHITE[7] = {"C major", "D minor", "E minor", "F major", "G major", "A minor", "B dim"};
    static const uint8_t KEY[7] = {60, 62, 64, 65, 67, 69, 71};
    for (int i = 0; i < 7; i++) assert(!strcmp(found(KEY[i]), WHITE[i]));
    assert(!strcmp(found(70), "Bb major") && !strcmp(found(66), "F# major") && !strcmp(found(61), "Db major"));
    find_chord(&p, 64);
    assert(p.chord[0] == 52 && p.chord[1] == 59 && p.chord[2] == 64 && p.chord[3] == 67);
    /* every key, scale and kind: four rising notes on that key (three octaves of it for the last kind), low, and out
     * of the scale when the key is in it */
    for (int tonic = 0; tonic < 12; tonic++)
        for (int mode = 0; mode < MODES; mode++)
            for (int kind = 0; kind < KINDS; kind++)
                for (int note = 40; note < 90; note++) {
                    in_key(tonic, mode, kind);
                    find_chord(&p, note);
                    uint32_t ladder = SCALES[mode].chords, at = (uint32_t)(note - tonic + 120) % 12;
                    assert(p.count == (kind == KINDS - 1 ? 3 : 4) && p.chord[0] % 12 == note % 12 && p.chord[0] >= 45 && p.chord[0] < 57);
                    for (int i = 1; i < p.count; i++) {
                        assert(p.chord[i] > p.chord[i - 1] && p.chord[i] - p.chord[0] <= 24);
                        if (ladder >> at & 1u) assert(ladder >> (uint32_t)(p.chord[i] - tonic + 120) % 12 & 1u);
                    }
                    chord_name(&p, &(Chord){{p.chord[0], p.chord[1], p.chord[2], p.chord[3]}, p.count}, name, sizeof name);
                    assert(name[0] >= 'A' && name[0] <= 'G' && strlen(name) < 24);
                }
    /* what musicians expect */
    in_key(9, 6, 0);                           /* A harmonic minor: the fifth step is major, the seventh diminished */
    assert(!strcmp(found(64), "E major") && !strcmp(found(68), "G# dim") && !strcmp(found(60), "C aug"));
    in_key(9, 6, 1);
    assert(!strcmp(found(64), "E 7") && !strcmp(found(57), "A minor major 7") && !strcmp(found(68), "G# dim 7"));
    in_key(0, 0, 1);
    assert(!strcmp(found(60), "C major 7") && !strcmp(found(67), "G 7") && !strcmp(found(62), "D minor 7") && !strcmp(found(71), "B minor 7 b5"));
    in_key(0, 0, 2);
    assert(!strcmp(found(60), "C major 9") && !strcmp(found(62), "D minor 9") && !strcmp(found(67), "G 9"));
    in_key(0, 0, 3);
    assert(!strcmp(found(60), "C sus2"));
    in_key(0, 0, 4);
    assert(!strcmp(found(60), "C sus4"));
    in_key(0, 0, 5);
    assert(!strcmp(found(60), "C 6") && !strcmp(found(62), "D minor 6"));
    in_key(0, 0, 6);
    assert(!strcmp(found(60), "C add 9") && !strcmp(found(69), "A minor add 9"));
    in_key(0, 0, 7);
    assert(!strcmp(found(60), "C open fifth") && !strcmp(found(71), "B F"));
    in_key(0, 0, 8);                           /* fourths, one on the other */
    find_chord(&p, 62);
    assert(p.chord[0] == 50 && p.chord[1] == 55 && p.chord[2] == 60 && p.chord[3] == 65);
    assert(!strcmp(found(62), "D minor 11") && !strcmp(found(60), "C major 11") && !strcmp(found(65), "F major 7 #11") && !strcmp(found(67), "G 11"));
    in_key(0, 0, 9);
    assert(!strcmp(found(60), "C major 13") && !strcmp(found(67), "G 13") && !strcmp(found(62), "D minor 13") && !strcmp(found(64), "E minor 7 b13"));
    in_key(0, 0, 10);
    assert(!strcmp(found(60), "C 6/9") && !strcmp(found(62), "D minor 6/9"));
    in_key(0, 0, 11);
    find_chord(&p, 62);
    assert(p.count == 3 && p.chord[0] == 50 && p.chord[1] == 62 && p.chord[2] == 74 && !strcmp(found(62), "D octaves"));
    in_key(11, 16, 1);                         /* B locrian: the white keys again, from B */
    assert(!strcmp(found(71), "B minor 7 b5") && !strcmp(found(60), "C major 7"));
    in_key(0, 20, 1);                          /* the diminished scale has a diminished seventh on every step */
    assert(!strcmp(found(60), "C dim 7") && !strcmp(found(62), "D dim 7"));
    in_key(0, 17, 0);                          /* C harmonic major: Ab, not G#, and a minor chord on the fourth step */
    assert(!strcmp(note_name(&p, 68), "Ab") && !strcmp(found(65), "F minor"));
    /* books that are made already: on the steps of the scale, in its chords, and they change with it */
    in_key(0, 0, 0);
    p.turns[READY] = 1;
    ready_book(&p);
    static const char *const AXIS[2][4] = {{"C major", "G major", "A minor", "F major"}, {"A minor 7", "E minor 7", "F major 7", "D minor 7"}};
    for (int i = 0; i < 4; i++) assert(p.pages == 4 && !strcmp(named(p.book[i].note, p.book[i].count), AXIS[0][i]));
    in_key(9, 1, 1);
    ready_book(&p);
    for (int i = 0; i < 4; i++) assert(p.pages == 4 && !strcmp(named(p.book[i].note, p.book[i].count), AXIS[1][i]));
    for (int tonic = 0; tonic < 12; tonic++)
        for (int mode = 0; mode < MODES; mode++)
            for (int kind = 0; kind < KINDS; kind++)
                for (int ready = 1; ready <= READIES; ready++) {
                    in_key(tonic, mode, kind);
                    p.turns[READY] = ready;
                    ready_book(&p);
                    assert(p.pages >= 2 && p.pages <= BOOK_MAX && p.pages == strlen(READY_STEPS[ready]));
                    for (int i = 0; i < p.pages; i++) {
                        const Chord *c = &p.book[i];
                        assert(c->count >= 3 && c->note[0] >= 45 && c->note[0] < 57 && fits_chords(c->note[0] - tonic, mode));
                        for (int j = 0; j < c->count; j++) assert(fits_chords(c->note[j] - tonic, mode));
                    }
                    if (READY_STEPS[ready][0] == '1') assert(p.book[0].note[0] % 12 == tonic);
                }
    p.turns[READY] = p.pages = 0;
    in_key(2, 2, 0);                           /* D dorian: a major chord on the fourth step */
    assert(!strcmp(found(67), "G major") && !strcmp(found(62), "D minor"));
    in_key(5, 0, 0);                           /* flat keys have flats */
    assert(!strcmp(found(70), "Bb major") && !strcmp(found(63), "Eb major"));
    scale_name(&p, name, sizeof name);
    assert(!strcmp(name, "F major"));
    in_key(4, 0, 0);                           /* and sharp keys sharps */
    assert(!strcmp(found(68), "G# minor") && !strcmp(found(63), "D# dim") && !strcmp(found(61), "C# minor"));
    in_key(10, 1, 0);
    scale_name(&p, name, sizeof name);
    assert(!strcmp(name, "Bb minor"));
    in_key(6, 13, 0);
    scale_name(&p, name, sizeof name);
    assert(!strcmp(name, "F# hungarian minor") && strlen(name) + 13 < 36);
    in_key(2, 6, 0);                           /* D harmonic minor: Bb, and C# */
    assert(!strcmp(note_name(&p, 70), "Bb") && !strcmp(note_name(&p, 61), "C#"));
    in_key(15 % 12, 15, 0);                    /* whole tone: every chord is augmented */
    assert(!strcmp(found(63), "Eb aug") || !strcmp(found(63), "D# aug"));
    /* chords by hand: the lowest note is the root if that makes a chord, or it comes after a stroke */
    in_key(0, 0, 0);
    assert(!strcmp(named((uint8_t[]){57, 60, 64, 67}, 4), "A minor 7") && !strcmp(named((uint8_t[]){60, 64, 67, 69}, 4), "C 6"));
    assert(!strcmp(named((uint8_t[]){57, 60, 65}, 3), "F major / A") && !strcmp(named((uint8_t[]){62, 67, 71}, 3), "G major / D"));
    assert(!strcmp(named((uint8_t[]){62, 64, 69}, 3), "D sus2") && !strcmp(named((uint8_t[]){60, 61, 62}, 3), "C Db D"));
    assert(!strcmp(named((uint8_t[]){62}, 1), "D") && !strcmp(named((uint8_t[]){62, 69}, 2), "D open fifth") && !*named((uint8_t[]){0}, 0));
    /* far below zero, where a phrase turned upside down can get: still the nearest of these */
    assert(nearest(-163, 1u << 5) == -163 && nearest(-164, 1u << 5) == -163 && nearest(-250, 0x091) == -252 && nearest(300, 0x091) == 300);
    /* the guide: every key fits, and goes to the nearest tone of the scale, the lower one of two */
    in_key(2, 9, 0);                           /* D minor pentatonic: D F G A C */
    assert(fit(&p, 61) == 61 && fits(&p, 62) && !fits(&p, 61));
    p.scale[GUIDE] = FITTED;
    static const uint8_t FITS[12] = {60, 60, 62, 62, 65, 65, 65, 67, 67, 69, 69, 72};
    for (int i = 0; i < 12; i++) assert(fit(&p, 60 + i) == FITS[i] && fit(&p, 72 + i) == FITS[i] + 12);
    for (int tonic = 0; tonic < 12; tonic++)
        for (int mode = 0; mode < MODES; mode++)
            for (int note = 0; note < 128; note++) {
                in_key(tonic, mode, 0);
                int to = fit(&p, note);
                assert(to >= 0 && to < 128 && abs(to - note) < 4 && (fits(&p, to) || note < 3 || note > 124) && (!fits(&p, note) || to == note));
            }
    puts("PASS  24 scales in 12 keys: one finger finds 12 kinds of chord, each by its name; every key fits; 12 ready-made books follow");
}

static float loud(int blocks)
{
    double sum = 0.0;
    for (int i = 0; i < blocks; i++) {
        block();
        for (int j = 0; j < 512; j++) sum += (double)buffer[j] * buffer[j];
    }
    return (float)(sum / blocks / 512.0);
}

static void test_weather(void)
{
    reset();
    assert(!block());                          /* off: not a sound */
    p.weather = 1;
    for (int place = 0; place < SCENES; place++) {
        p.place = (uint8_t)place;
        p.air[STORM] = 0;
        loud(900);
        float quiet = loud(2600);              /* 15 s: a few waves */
        assert(quiet > 25.0f * 25.0f && quiet < 900.0f * 900.0f);
    }
    p.place = TEMPLE;
    p.air[STORM] = 100;
    uint8_t before = synth.weather.flash;
    p.boom++;
    int peak = 0;
    for (int i = 0; i < 700; i++) { int now = block(); if (now > peak) peak = now; }
    assert(synth.weather.flash != before && peak > 2000);
    before = synth.weather.flash;
    loud(15000);
    int bolts = (uint8_t)(synth.weather.flash - before);
    assert(bolts >= 2 && bolts < 40);          /* by itself, in a minute and a half */
    p.weather = 0;
    loud(2500);
    assert(!block());
    printf("PASS  weather for every picture, thunder (%d in 87 s), silence when off\n", bolts);
}

static void test_drum(void)
{
    reset();
    p.patch = DRUM;
    p.knob[HALL] = 0;
    p.echo = 0;
    key_change(&p, 1, 45, 110);
    float hit = loud(40);
    loud(600);
    float later = loud(40);
    touch_key(&p, 1, 110);
    loud(200);
    float roll = loud(200);
    assert(hit > 60.0f * later && roll > 12.0f * later);
    key_change(&p, 1, 45, 0);
    loud(1700);
    assert(block() < 5);
    puts("PASS  the drum strikes, dies away and rolls under pressure");
}

static void test_piano(void)
{
    reset();
    p.patch = DUST;
    for (int note = 24; note < 108; note += 7) {
        key_change(&p, 3, (uint8_t)note, 100);
        int early = 0, late = 0;
        for (int i = 0; i < 60; i++) { int now = block(); if (now > early) early = now; }
        for (int i = 0; i < 1400; i++) block();
        for (int i = 0; i < 60; i++) { int now = block(); if (now > late) late = now; }
        assert(early > 1200 && late < early / 3);     /* a held key dies away */
        key_change(&p, 3, (uint8_t)note, 0);
    }
    puts("PASS  piano notes strike and die away while held");
}

static void test_ranges(void)
{
    reset();
    p.echo = p.arp = 1;
    for (int i = 0; i < KNOBS; i++) p.knob[i] = 100;
    p.pulse[TEMPO] = 180;
    p.pulse[SHINE] = p.pulse[LOUD] = 100;
    p.weather = 1;
    p.air[AIR] = p.air[STORM] = 100;
    p.turns[BARS] = 1;
    for (int i = 0; i < 640; i++) {
        p.patch = (uint8_t)(i % PATCHES);
        p.section = (uint8_t)(i % SECTIONS);
        p.ribbon = (i % 9) - 4;
        player_midi(&p, 0x91, (uint8_t)(i & 127), 127);
        if (!(i % 8)) catch_chord(&p);
        p.place = (uint8_t)(i % SCENES);
        if (i == 200) while (write_page(&p)) ;
        if (i == 220) p.turning = 1;
        p.turns[ORDER] = i / 100 % 3;
        for (int j = 0; j < 5; j++) block();
    }
    player_midi(&p, 0xb0, 123, 0);
    p.weather = 0;
    assert(!p.count && !p.turning);
    for (int j = 0; j < 2750; j++) block();
    assert(block() < 10);
    puts("PASS  MIDI range, stealing, overlapping backing chords and maximum effects");
}

/* A new backing chord sounds over the old one while that fades: eight voices. With too much to do
 * already, its notes take the voices of the old chord instead, and a note they share goes on. */
static int backing(void)
{
    int n = 0;
    for (int i = 0; i < BED_VOICES; i++) n += synth.bed[i].key.active;
    return n;
}
static void test_crowd(void)
{
    static const uint8_t ONE[4] = {48, 55, 60, 64}, TWO[4] = {53, 60, 65, 69};      /* they share one note */
    for (int full = 0; full < 2; full++) {
        reset();
        memcpy(p.chord, ONE, 4);
        p.count = 4;
        for (int j = 0; j < 400; j++) block();
        int loud = block();
        assert(backing() == 4 && loud > 300);
        uint32_t kept = 0;
        for (int i = 0; i < BED_VOICES; i++) if (synth.bed[i].key.note == 60) kept = synth.bed[i].a;
        synth.full = (uint32_t)full;
        memcpy(p.chord, TWO, 4);
        int most = 0, least = 32000, peak = 0;
        for (int j = 0; j < 40; j++) {
            int now = block();
            if (backing() > most) most = backing();
            if (j && now < least) least = now;
            if (now > peak) peak = now;
        }
        assert(most == (full ? 4 : 7) && least > loud / 4 && peak < loud * 2);     /* no hole, and no bang */
        int same = 0;
        for (int i = 0; i < BED_VOICES; i++) same |= synth.bed[i].key.note == 60 && synth.bed[i].gate && synth.bed[i].a != kept;
        assert(same);                                  /* the shared note was not started again: its wave has moved on */
        synth.full = 0;
        for (int j = 0; j < 1200; j++) block();
        assert(backing() == 4);
    }
    puts("PASS  a new backing chord fades in over the old one, or takes its voices when there is too much to do");
}

static void test_patch(int patch)
{
    reset();
    p.patch = (uint8_t)patch;
    FILE *f = fopen("out/probe.raw", patch ? "ab" : "wb");
    assert(f);
    key_change(&p, 7, 60, 77);
    for (int j = 0; j < 512; j++) {
        if (j == 202) touch_key(&p, 7, 124);
        if (j == 359) key_change(&p, 7, 60, 0);
        block();
        assert(fwrite(buffer, sizeof buffer, 1, f) == 1);
    }
    fclose(f);
}

int main(void)
{
    test_play();
    test_boom();
    test_pulse();
    test_book();
    test_clock();
    test_weather();
    test_alone();
    test_take();
    test_finder();
    test_piano();
    test_drum();
    test_ranges();
    test_crowd();
    for (int j = 0; j < PATCHES; j++) test_patch(j);
    return 0;
}
