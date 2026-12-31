/* SPDX-License-Identifier: GPL-3.0-only */
/* Hours of nonsense, with the compiler's checks for memory and arithmetic: any key, knob, chord,
 * layer, MIDI clock and setup, at any moment. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sound.h"
#include "alone.h"
#include "take.h"

static Synth synth;
static Space room;
static Player p;
static Alone alone = {.seed = 7};
static Take take, back;
static Packed packed;
static uint32_t seed = 1, ms = 1000, frames;
static uint32_t any(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; }

static int32_t clock_units(void)
{
    const Pulse *u = &synth.pulse;
    if (!u->on || u->steps == ~0u) return -1;
    return (int32_t)(u->steps * UNITS) + clampi((int)((1.0f - u->wait / u->length) * (float)UNITS), 0, UNITS - 1);
}

static void something(void)
{
    uint32_t k = any(27), n = any(100);
    if (n < 40) key_change(&p, (uint8_t)k, (uint8_t)(53 + k + 12 * any(3)), (uint8_t)(any(2) * (1 + any(127))));
    else if (n < 52) player_midi(&p, (uint8_t)(0x80 + 16 * any(7)), (uint8_t)any(128), (uint8_t)any(128));
    else if (n < 56) p.patch = (uint8_t)any(PATCHES);
    else if (n < 60) catch_chord(&p), p.turning = 0;
    else if (n < 62) find_chord(&p, 53 + (int)k), p.turning = 0;
    else if (n < 63) {                                  /* the scale, the kind of chord, and their names in too little room */
        char name[40], small[1 + 39];
        p.scale[TONIC] = (int32_t)any(12), p.scale[MODE] = (int32_t)any(MODES), p.scale[GUIDE] = (int32_t)any(3), p.own[KIND] = (int32_t)any(KINDS);
        scale_name(&p, name, sizeof name);
        chord_name(&p, &synth.now, small, 1 + (int)any(39));
        key_change(&p, (uint8_t)k, (uint8_t)fit(&p, (int)any(128)), (uint8_t)(1 + any(127)));
    }
    else if (n < 64 && any(2)) write_page(&p);
    else if (n < 64) p.turns[READY] = (int32_t)(1 + any(READIES)), ready_book(&p);
    else if (n < 66 && p.pages) p.turning ^= 1u, p.turn_serial++;
    else if (n < 68 && p.pages) p.jump_to = (uint8_t)any(p.pages), p.jump++;
    else if (n < 69 && p.pages) p.pages--, p.turning = p.turning && p.pages;
    else if (n < 71) p.arp ^= 1u;
    else if (n < 79) take_rec(&take, &p, clock_units(), ms);
    else if (n < 81) take_erase(&take, &p);
    else if (n < 82) take.resting ^= 1u;
    else if (n < 84 && take.layers) take.muted ^= (uint8_t)(1u << any(take.layers));
    else if (n < 86) {                                  /* another machine's clock: it starts, jumps, stops */
        p.follow = (uint8_t)any(2);
        p.halted = (uint8_t)(p.follow && !any(4));
        p.sixteenth = 44100.0f * 15.0f / (float)(40 + any(141));
        p.ticks = any(3) ? p.ticks + any(96) : ~0u;
        if (!any(3)) p.turn_serial++;
    } else if (n < 88) {
        take_pack(&take, &packed);
        if (take.layers && !take.rec) {
            assert(take_unpack(&back, &packed) && back.count == take.count && back.layers == take.layers);
            if (!any(3)) take_quiet(&take, &p), back.silenced = p.silenced, take = back;
        }
        if (!any(4)) {                                  /* a damaged record must not do harm either */
            for (uint32_t i = 0; i < 20u; i++) ((uint8_t *)&packed)[any(sizeof packed)] = (uint8_t)any(256);
            packed.version = 1;
            take_quiet(&take, &p);
            take_unpack(&take, &packed);
            take.silenced = p.silenced;
        }
    } else if (n < 92) p.knob[any(4)] = (int32_t)any(101);
    else if (n < 93) p.pulse[TEMPO] = 40 + (int32_t)any(141), p.pulse[FIGURE] = (int32_t)any(FIGURES);
    else if (n < 94) p.turns[BARS] = 1 + (int32_t)any(8), p.turns[ORDER] = (int32_t)any(3), p.turns[TRANSPOSE] = (int32_t)any(13) - 6;
    else if (n < 95) p.fx[ECHO] = (int32_t)any(11) * 10, p.fx[TIME] = (int32_t)any(TIMES), p.fx[REPEATS] = (int32_t)any(11) * 10;
    else if (n < 96) p.env[any(2)] = (int32_t)any(11) * 10, p.lfo[any(3)] = (int32_t)any(11) * 10;
    else if (n < 97) p.weather ^= 1u, p.place = (uint8_t)any(16), p.air[STORM] = (int32_t)any(101);
    else if (n < 98) p.strike = (uint8_t)k, p.boom++;
    else if (n < 99) p.sustain ^= 1u, release_pedal(&p);
    else p.section = (uint8_t)any(SECTIONS), p.ribbon = (int32_t)any(25) - 12;
}

int main(int argc, char **argv)
{
    static int32_t out[2 * 256];
    uint32_t runs = argc > 1 ? (uint32_t)atoi(argv[1]) : 12u, first = argc > 2 ? (uint32_t)atoi(argv[2]) : 1u;
    for (uint32_t run = first; run < first + runs; run++) {
        seed = run * 7919u;
        p = initial;
        take_empty(&take);
        take = (Take){.knob = {100, 1}, .silenced = p.silenced};
        synth_init(&synth);
        uint32_t busy = 1 + any(60), quiet = 0;
        for (uint32_t block = 0; block < 12000u; block++) {
            if (!any(200)) busy = 1 + any(60);
            if (!any(300)) synth.full ^= 1u;             /* how long the chip took: new chords take the voices of old ones */
            if (!any(700)) synth.busy ^= 1u;
            if (!quiet && !any(1500)) quiet = 1200;
            if (quiet) quiet--; else if (!any(busy)) something();
            remember(&alone, &p, ms);
            take_pass(&take, &p, &synth.now, clock_units(), ms);
            if (quiet && quiet < 1100) play_alone(&alone, &p, &synth.now, synth.pulse.steps, synth.pulse.on ? synth.pulse.length / 44.1f : 0.0f, ms);
            else stop_alone(&alone, &p);
            for (int i = 0; i < take.count; i++) assert(take.note[i].layer >= 1 && take.note[i].layer <= take.layers + 1 && take.note[i].note < 128);
            assert(take.count <= TAKE_NOTES && take.layers <= TAKE_LAYERS && (!take.layers || take.length >= 125));
            render(&synth, &room, &p, out, 256);
            frames += 256;
            ms = 1000 + (uint32_t)((uint64_t)frames * 10u / 441u);
            for (int i = 0; i < 512; i++) assert(out[i] > -2147483647 - 1 && out[i] < 2147483647);
        }
        float level = 0;
        for (int i = 0; i < 512; i++) level += fabsf((float)out[i]);
        assert(isfinite(level) && isfinite(synth.pulse.wait));
    }
    printf("PASS  %u times 70 seconds of nonsense: no memory or arithmetic error\n", runs);
    return 0;
}
