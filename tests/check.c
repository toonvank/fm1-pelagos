/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sound.h"
#include "alone.h"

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
    assert(synth.horn.pitch > 61.0f && synth.horn.pitch < 65.0f && synth.horn.amp > .90f);
    key_change(&p, 12, 65, 0);
    block();
    assert(synth.horn.key.note == 61);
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
    for (int pulse = 0; pulse < 2; pulse++) {
        reset();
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
            if (pulse) assert(synth.pulse.wait > synth.pulse.length * .7f);        /* on a sixteenth */
            if (!h.size) { ends++; on_chord += note % 12 == 9 || note % 12 == 0 || note % 12 == 4; }
            notes++;
            was = note;
        }
        assert(was && ends > 8 && ends < 40 && notes > 3 * ends && on_chord == ends);
        assert(h.count == 5);                                  /* it does not learn from itself */
        stop_alone(&h, &p);
        for (int k = 0; k < LIVE_COUNT; k++) assert(!p.key[k].down);
        printf("PASS  left alone it plays on%s: %d notes in %d phrases, each ending on the chord\n", pulse ? " in time" : "", notes, ends);
    }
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
    test_piano();
    test_drum();
    test_ranges();
    for (int j = 0; j < PATCHES; j++) test_patch(j);
    return 0;
}
