/* SPDX-License-Identifier: GPL-3.0-only */
/* PELAGOS voice engine. Only the audio task owns these oscillators and filters.
 * The host tests include this file with exactly the same generated tables. */
#pragma once
#include "player.h"
#include "waves.h"

#define HZ_PHASE (4294967296.0f / 44100.0f)
enum { STEP = 32, BED_VOICES = 2 * CHORD_MAX };

/* One interpolated reading, Q15. Voices add several of these and convert the sum once. */
static inline int32_t read_wave(const int16_t *table, uint32_t phase)
{
    const int16_t *at = table + (phase >> 22);
    int32_t here = at[0];
    return here + (((at[1] - here) * (int32_t)((phase >> 7) & 32767u)) >> 15);
}

static inline float wave(const int16_t *table, uint32_t phase)
{
    return (float)read_wave(table, phase) * (1.0f / 32768.0f);
}

static inline float follow(float current, float target, float ms)
{
    return current + (target - current) * ((float)STEP / ((float)STEP + 44.1f * ms));
}

#include "space.h"
#include "pulse.h"
#include "weather.h"

typedef struct {
    Key key;
    uint8_t gate, bed, root;
    uint32_t a, b, c, d, vibrato, drift, roll, e, ring;
    float pitch, pan, touch, amp, gain, onset, bloom, hit, body, bass;
    float hp, band, low, previous, fade;
    const int16_t *string, *choir;
    int16_t mouth, shaped;         /* the singer: how far open, and what her waveform was made for */
    uint8_t sung;
} Voice;

/* Every two notes of the strings and the choir have a waveform in flash. Reading those directly misses the
 * cache all the time, so a voice moves to a copy in RAM, one table a block. */
enum { TABLE = 1025, SOLOS = 4, SUNG = LIVE_COUNT + 2 * BED_VOICES, TABLES = SUNG + 4 };
/* Sounds with one voice glide from key to key: one for the hands, and one for each such sound in the take. */

typedef struct {
    Voice live[LIVE_COUNT], solo[SOLOS], bed[BED_VOICES];
    float knob[KNOBS], mix, bend;
    float boom, fall, thud, rumble, deep;
    uint32_t boom_phase, wow, flutter;
    float wobble;                  /* the piano's tape, in semitones */
    Pulse pulse;
    Chord now;                     /* the chord that sounds */
    Weather weather;
    uint8_t boom_seen;
    uint32_t seed, busy, full;     /* busy: the last block took too long, hurry the tails; full: no time for two chords at once */
    int16_t table[TABLES][TABLE + 1];
} Synth;

/* The piano's strings, one waveform for every six semitones, made at power-on: there is more
 * room in RAM than in flash. Struck near an eighth of its length, a string has a weak eighth partial. */
enum { HAMMERS = 14 };
static int16_t hammer[HAMMERS][TABLE + 1];
static void build_hammers(void)
{
    for (int t = 0; t < HAMMERS; t++) {
        float hz = pitch_hz[24 + 6 * t + 2], share[44], peak = 0.0f;
        int partials = clampi((int)(13500.0f / pitch_hz[24 + 6 * t + 6]), 1, 44);
        for (int k = 1; k <= partials; k++) {
            float f = hz * (float)k * (1.0f / 3300.0f), hit = wave(sinus, (uint32_t)k * 268435456u);
            share[k - 1] = (.14f + (hit < 0.0f ? -hit : hit)) / ((float)k * (1.0f + f * f));
        }
        for (int pass = 0; pass < 2; pass++)           /* find the peak, then write */
            for (int i = 0; i < TABLE; i++) {
                float x = 0.0f;
                for (int k = 1; k <= partials; k++)
                    x += share[k - 1] * (float)sinus[(uint32_t)(k * i + k * k * 37) & 1023u];
                if (pass) hammer[t][i] = (int16_t)(x * 31000.0f / peak);
                else if (x > peak || -x > peak) peak = x < 0.0f ? -x : x;
            }
    }
}

static void synth_init(Synth *s)
{
    if (!hammer[0][100] && !hammer[0][300]) build_hammers();
    s->pulse = (Pulse){.table = saw[8]};
    s->now = (Chord){.count = 0};
    s->weather = (Weather){.seed = 90210, .damp = 1.0f, .centre = 400.0f};
    s->wow = s->flutter = 0;
    s->wobble = 0.0f;
    for (int i = 0; i < LIVE_COUNT; i++) s->live[i] = (Voice){.gate = 0};
    for (int i = 0; i < BED_VOICES; i++) s->bed[i] = (Voice){.gate = 0};
    for (int i = 0; i < SOLOS; i++) s->solo[i] = (Voice){.gate = 0};
    s->seed = 115093;
    s->busy = s->full = 0;
    s->mix = .5f;
    s->bend = 0.0f;
    s->boom = s->fall = s->thud = s->rumble = 0.0f;
    s->boom_phase = s->boom_seen = 0;
    for (int k = 0; k < KNOBS; k++) s->knob[k] = (float)initial.knob[k] * .01f;
}

static void start_voice(Synth *s, Voice *v, const Key *k, int bed)
{
    uint32_t salt = s->seed = s->seed * 1664525u + 1013904223u;
    float pan = (float)((int)((salt >> 24) & 15u) - 7) * (bed ? .047f : .024f);
    *v = (Voice){.key = *k, .gate = 1, .bed = (uint8_t)bed, .pitch = (float)k->note,
                 .pan = one_voice(k->patch) ? 0.0f : pan,
                 .a = salt, .b = salt * 41u, .c = salt * 89u, .d = salt * 7u,
                 .vibrato = salt * 9u, .drift = salt * 13u,
                 .onset = 1.0f, .hit = 1.0f, .body = 1.0f, .fade = v->previous,
                 .string = bow[(clampi(k->note, 24, 107) - 24) / 2],
                 .choir = vowel[(clampi(k->note, 24, 107) - 24) / 2]};
    if (k->patch == DUST || k->patch == DRUM) v->bass = 1.0f;     /* the thud of the hammer or the mallet */
    if (k->patch == REED) v->body = 0.0f;
}

static int to_ram(const int16_t **from, int16_t *to)
{
    if (*from == to) return 0;
    for (int i = 0; i < TABLE; i++) to[i] = (*from)[i];
    *from = to;
    return 1;
}

static void move_table(Synth *s)
{
    for (int i = 0; i < LIVE_COUNT; i++) {
        Voice *v = &s->live[i];
        if (!v->key.active) continue;
        if (v->key.patch == SILK && to_ram(&v->string, s->table[i])) return;
        if ((v->key.patch == CHOIR || v->key.patch == WORLD) && to_ram(&v->choir, s->table[i])) return;
    }
    for (int i = 0; i < BED_VOICES; i++) {
        Voice *v = &s->bed[i];
        if (!v->key.active) continue;
        if (to_ram(&v->string, s->table[LIVE_COUNT + 2 * i])) return;
        if (to_ram(&v->choir, s->table[LIVE_COUNT + 2 * i + 1])) return;
    }
}

/* The singer's waveform is made for the note and for how far her mouth is open, once a block while
 * either changes. She has two tables, and goes from one to the other within that block. */
static void shape_mouth(Synth *s)
{
    for (int i = 0; i < 2; i++) {
        Voice *v = &s->solo[i ? 3 : 0];
        int note = v->key.note, turned = v->mouth - v->shaped;
        if (!v->key.active || v->key.patch != VOICE || (note == v->sung && turned > -7 && turned < 7)) continue;
        int16_t *one = s->table[SUNG + 2 * i], *two = s->table[SUNG + 2 * i + 1], *to = v->choir == one ? two : one;
        const int16_t *oo = hum[(clampi(note, 24, 107) - 24) / 2], *ah = vowel[(clampi(note, 24, 107) - 24) / 2];
        for (int j = 0; j < TABLE; j++) to[j] = (int16_t)(oo[j] + ((ah[j] - oo[j]) * v->mouth >> 8));
        v->string = v->choir;
        v->choir = to;
        v->bass = 0.0f;                                /* all of the old one, none of the new one */
        v->shaped = v->mouth;
        v->sung = (uint8_t)note;
    }
}

static void follow_key(Synth *s, Voice *v, const Key *k)
{
    if (!k || !k->active) {
        v->gate = 0;
        v->key.touch = 0;
    } else if (v->gate && (k->serial == v->key.serial || (one_voice(k->patch) && k->patch == v->key.patch))) {
        /* A second finger on the horn changes pitch without a new attack. */
        v->key = *k;
    } else {
        start_voice(s, v, k, 0);
    }
}

/* A backing voice that began a moment ago still reads its waves from the flash, which is slow. */
static int bed_moving(const Synth *s)
{
    for (int i = 0; i < BED_VOICES; i++) {
        const Voice *v = &s->bed[i];
        if (v->key.active && (v->string != s->table[LIVE_COUNT + 2 * i] || v->choir != s->table[LIVE_COUNT + 2 * i + 1])) return 1;
    }
    return 0;
}

static void sync_voices(Synth *s, const Player *p)
{
    chord_now(&s->now, &s->pulse, p);
    const Key *solo[SOLOS] = {0};
    for (int i = 0; i < LIVE_COUNT; i++) {
        const Key *k = &p->key[i];
        if (k->active && one_voice(k->patch)) {
            const Key **best = &solo[!by_take(k) ? 0 : k->patch == HORN ? 1 : k->patch == REED ? 2 : 3];
            if (!*best || k->down > (*best)->down ||
                (k->down == (*best)->down && p->serial - k->serial < p->serial - (*best)->serial))
                *best = k;
            k = 0;
        }
        follow_key(s, &s->live[i], k);
    }
    for (int i = 0; i < SOLOS; i++) follow_key(s, &s->solo[i], solo[i]);

    /* Common tones keep their phase. Old notes can fade under a complete
     * replacement chord without taking a single key from the player. When there is no time
     * for two chords at once, the new notes take the voices of the old ones, at half their level. */
    int room = !bed_moving(s);                         /* one new note at a time: the root, then the others */
    for (int i = 0; i < BED_VOICES; i++) s->bed[i].gate = 0;
    for (int i = 0; i < s->now.count; i++) {
        uint8_t note = s->now.note[i];
        Voice *pick = 0, *old = 0;
        for (int j = 0; j < BED_VOICES; j++) {
            Voice *v = &s->bed[j];
            if (v->gate) continue;
            if (v->key.active && v->key.note == note) { pick = v; old = 0; break; }
            if (!pick || v->amp < pick->amp) pick = v;
            int stays = 0;
            for (int n = 0; n < s->now.count; n++) stays |= s->now.note[n] == v->key.note;
            if (s->full && v->key.active && !stays && (!old || v->amp > old->amp)) old = v;
        }
        if (old) pick = old;
        if (!pick->key.active || pick->key.note != note) {
            if (!room) continue;
            room = 0;
            Key k = {.patch = SILK, .velocity = 91, .note = note, .active = 1, .loud = 100};
            float had = old ? pick->amp * .5f : 0.0f;
            start_voice(s, pick, &k, 1);
            pick->amp = had;
        }
        pick->gate = 1;
        pick->root = i == 0;
    }
}

static float frequency(float pitch)
{
    if (pitch <= 0.0f) return pitch_hz[0];
    if (pitch >= 127.0f) return pitch_hz[127];
    int lo = (int)pitch;
    return pitch_hz[lo] + (pitch - (float)lo) * (pitch_hz[lo + 1] - pitch_hz[lo]);
}

/* Pitch in semitones. Pressure in this instrument also increases the depth
 * of vibrato, after the initial pitch scoop has had time to settle. */
static void render_voice(Voice *v, const Synth *s, const Player *p, float *l, float *r)
{
    if (!v->key.active) return;
    static const float attack[]  = {96.0f, 41.0f, 2.8f, 215.0f, 282.0f, 230.0f, 1.3f, 1.0f, 30.0f, 105.0f, 170.0f, 1.0f};
    static const float release[] = {215.0f, 139.0f, 322.0f, 363.0f, 438.0f, 386.0f, 190.0f, 880.0f, 120.0f, 260.0f, 420.0f, 1500.0f};
    static const float times[11] = {.12f, .2f, .32f, .5f, .72f, 1.0f, 1.5f, 2.3f, 3.5f, 5.2f, 8.0f};     /* what ENV does to them */
    const int patch = v->key.patch, bed = v->bed;
    float vel = (float)v->key.velocity * (1.0f / 127.0f);
    float swell = bed ? .57f : s->knob[SWELL];
    float tone = bed ? .50f : s->knob[TONE];
    float touch = (float)(v->key.touch > p->pressure ? v->key.touch : p->pressure) * (1.0f / 127.0f);
    v->touch = follow(v->touch, bed ? 0.0f : touch, 38.0f);
    float force = v->touch;
    float rise = bed ? 392.0f : attack[patch] * (1.60f - 1.2f * vel);
    float leave = bed ? 407.0f : release[patch];
    if (!bed) {                                        /* a slow attack also softens what is struck */
        int slow = p->env[ATTACK] - 50;
        rise = rise * times[p->env[ATTACK] / 10] + (slow > 0 ? (float)slow * 5.0f : 0.0f);
        leave *= times[p->env[RELEASE] / 10];
    }
    v->amp = follow(v->amp, (float)v->gate, v->gate ? rise : s->busy ? 24.0f : leave);
    if (!v->gate && v->amp < .0012f) { *v = (Voice){.gate = 0}; return; }
    v->onset = follow(v->onset, 0.0f, patch == NIGHT ? 139.0f : 47.0f);
    v->bloom = follow(v->bloom, 1.0f, rise * 2.4f);
    v->hit = follow(v->hit, 0.0f, patch == GLASS ? 186.0f : patch == DUST ? 330.0f : patch == DRUM ? 115.0f : patch == BELL ? 430.0f : 566.0f);
    if (patch == GLASS) v->body = follow(v->body, 0.0f, 1780.0f);
    if (one_voice(patch)) v->pitch = follow(v->pitch, (float)v->key.note, patch == VOICE ? 58.0f : patch == REED ? 26.0f : 37.0f);
    float vib = wave(sinus, v->vibrato), drift = wave(sinus, v->drift);
    float age = (float)p->lfo[DRIFT] * (1.0f / 30.0f), speed = .55f + .009f * (float)p->lfo[SPEED];
    v->vibrato += (uint32_t)((4.81f + .62f * v->pan + .16f * drift + (patch == VOICE ? .7f : 0.0f)) * speed * (STEP * HZ_PHASE));
    v->drift += (uint32_t)((.19f + .095f * v->pan) * (STEP * HZ_PHASE));
    static const float scoops[] = {.23f, .42f, .035f, .035f, .035f, .69f, 0.0f, 0.0f, .80f, .30f, .20f, 0.0f};
    static const float sings[] = {.016f, .016f, .016f, .016f, .016f, .016f, .016f, .016f, .055f, .085f, .016f, .004f};
    float depth = bed ? .018f : sings[patch] + (patch == VOICE ? .24f : .15f) * force + .0018f * (float)p->wheel + .0034f * (float)p->lfo[DEPTH];
    float scoop = scoops[patch];
    float pitch = v->pitch + (bed ? 0.0f : s->bend) + depth * v->bloom * vib
                  + .017f * age * drift - v->onset * scoop;
    if (patch == DUST)                                 /* the tape, and nobody has tuned it for years */
        pitch += s->wobble * (1.0f + 2.2f * force) + (float)((v->key.note * 37) % 17 - 8) * .0085f;
    float hz = frequency(pitch);
    float step = hz * HZ_PHASE;
    float spread = (patch == HORN ? .00105f : patch == REED ? .0006f : patch == SUN ? .00187f : patch == WORLD ? .0021f : .00314f)
                   * (.86f + .14f * age) + .00074f * age * drift;
    uint32_t da = (uint32_t)(step * (1.0f - spread));
    uint32_t db = (uint32_t)(step * (1.0f + spread));
    uint32_t dc = (uint32_t)step;

    float level = (.35f + .65f * vel) * (.16f + .74f * swell + .31f * force);
    if (bed) level = .37f * s->knob[BED];
    else if (patch == HORN) level *= 1.22f;
    else if (patch == REED) level *= 1.30f;
    else if (patch == VOICE) level *= 1.12f;
    else if (patch == BELL) level = (.14f + .86f * vel) * (.62f + .50f * swell);
    else if (patch == GLASS) level *= .94f * v->body;
    else if (patch == NIGHT) level *= 1.07f;
    else if (patch == DRUM) level = .84f * (.10f + .90f * vel) * (.80f + .55f * swell);
    else if (patch == DUST) level = (.12f + .88f * vel) * (.92f + .74f * swell) * (.56f * v->body + .44f * v->hit) * (1.36f - .006f * (float)v->key.note);
    level *= (float)v->key.loud * .01f;
    float amp = v->gain;
    v->gain = level * v->amp;
    float d_amp = (v->gain - amp) * (1.0f / STEP);
    float raw[STEP];

    if (patch == SILK || patch == CHOIR) {
        const int16_t *string = v->string, *choir = v->choir;
        float color = .09f + .57f * tone + .21f * force;
        float bottom = v->root && v->key.note >= 33 ? .25f : 0.0f;
        v->bass = follow(v->bass, bottom, 184.0f);
        uint32_t dd = dc >> 1;
        dc = (uint32_t)(step * (1.0f + .0016f * vib));
        /* A backing voice is two bows and one singer; a played one is a pair of either. */
        const float unit = .75f / 32768.0f;
        uint32_t a = v->a, b = v->b, c = v->c, d = v->d;
        float low = v->low;
        if (bed) {
            float bows = unit * (1.0f - s->mix), singer = unit * 1.6f * s->mix;
            float bass = v->bass * (1.0f / 32768.0f);
            for (int j = 0; j < STEP; j++) {
                a += da; b += db; c += dc; d += dd;
                float x = bows * (float)(read_wave(string, a) + read_wave(string, b))
                          + singer * (float)read_wave(choir, c);
                low += color * (x - low);
                raw[j] = low + bass * (float)read_wave(sinus, d);
            }
        } else {
            const int16_t *table = patch == CHOIR ? choir : string;
            if (patch == CHOIR) da = dc;
            for (int j = 0; j < STEP; j++) {
                a += da; b += db;
                low += color * (unit * (float)(read_wave(table, a) + read_wave(table, b)) - low);
                raw[j] = low;
            }
        }
        v->a = a; v->b = b; v->c = c; v->d = d; v->low = low;
    } else if (patch == VOICE) {
        /* One singer, recorded twice. Pressure opens the mouth and brings more air. */
        v->bass = v->bass < .9f ? v->bass + (float)STEP / 256.0f : 1.0f;
        v->mouth = (int16_t)clampi((int)(256.0f * (.10f + .30f * tone + .95f * force)), 0, 256);
        float color = .13f + .30f * tone + .28f * force, fresh = v->bass * (1.0f / 32768.0f), old = (1.0f - v->bass) * (1.0f / 32768.0f);
        float air = (.010f + .030f * force) * (.4f + tone) / 32768.0f;
        const int16_t *now = v->choir, *before = old > 0.0005f / 32768.0f ? v->string : v->choir;
        uint32_t a = v->a, b = v->b, d = v->d;
        float low = v->low, breath = v->hp;
        da = (uint32_t)(step * .9991f);
        db = (uint32_t)(step * (1.0011f + .0007f * drift));
        for (int j = 0; j < STEP; j++) {
            a += da; b += db;
            d = d * 1664525u + 1013904223u;
            float x = fresh * (float)(read_wave(now, a) + (read_wave(now, b) >> 1));
            if (before != now) x += old * (float)(read_wave(before, a) + (read_wave(before, b) >> 1));
            low += color * (x - low);
            float n = (float)((int32_t)d >> 16) * air;
            breath += .22f * (n - breath);
            raw[j] = low * 1.3f + n - breath;
        }
        v->a = a; v->b = b; v->d = d; v->low = low; v->hp = breath;
    } else if (patch == BELL) {
        /* A great bell: the hum an octave below, the note, its minor third, and what is left of the
         * blow. Lean on it and it passes through a ring modulator, as on the CS-80. */
        v->body = follow(v->body, 0.0f, 1500.0f + 900000.0f / (hz + 120.0f));
        float ring = v->body, blow = (.35f + .9f * tone) * v->hit, beat = 1.0f + .22f * vib;
        float g0 = .34f * ring, g1 = .40f * ring, g2 = .26f * ring * beat, g3 = hz < 8000.0f ? .34f * ring * ring * (.4f + tone) + .3f * blow : 0.0f;
        float g4 = hz < 5500.0f ? .30f * blow : 0.0f, g5 = hz < 4000.0f ? .24f * blow * v->hit : 0.0f, metal = .85f * force;
        uint32_t a = v->a, b = v->b, c = v->c, d = v->d, e = v->e, f = v->roll, m = v->ring;
        da = (uint32_t)(step * .5f); db = (uint32_t)step; dc = (uint32_t)(step * 1.1892f);
        uint32_t dd = (uint32_t)(step * 2.003f), de = (uint32_t)(step * 3.011f), df = (uint32_t)(step * 4.166f), dm = (uint32_t)(step * 1.4142f);
        for (int j = 0; j < STEP; j++) {
            a += da; b += db; c += dc; d += dd; e += de; f += df; m += dm;
            float x = g0 * wave(sinus, a) + g1 * wave(sinus, b) + g2 * wave(sinus, c) + g3 * wave(sinus, d) + g4 * wave(sinus, e) + g5 * wave(sinus, f);
            raw[j] = x * (1.0f - metal + 1.6f * metal * wave(sinus, m));
        }
        v->a = a; v->b = b; v->c = c; v->d = d; v->e = e; v->roll = f; v->ring = m;
    } else if (patch == GLASS) {
        /* Struck glass: a pair of detuned tines under two short, inharmonic
         * modes. Suppress modes before they reach the folding frequency. */
        float chime = (.23f + .67f * tone + .26f * force) * vel * v->hit;
        float p2 = hz < 9000.0f ? .24f * (v->body + chime) : 0.0f;
        float p3 = hz < 5800.0f ? .31f * chime : 0.0f;
        float p5 = hz < 3730.0f ? .21f * chime : 0.0f;
        da = (uint32_t)step;
        db = (uint32_t)(step * 1.00145f);
        dc = p3 ? (uint32_t)(step * 3.129f) : 0;
        uint32_t dd = p5 ? (uint32_t)(step * 5.267f) : 0;
        for (int j = 0; j < STEP; j++) {
            v->a += da; v->b += db; v->c += dc; v->d += dd;
            raw[j] = .41f * wave(sinus, v->a) + .21f * wave(sinus, v->b)
                     + p2 * wave(sinus, v->b * 2u) + p3 * wave(sinus, v->c) + p5 * wave(sinus, v->d);
        }
    } else if (patch == DRUM) {
        /* A kettledrum: the two rings that carry the pitch, a fifth apart, two higher ones that
         * leave first, and the mallet. Pressure rolls it. */
        v->body = follow(v->body, 0.0f, 520.0f + 90000.0f / (hz + 40.0f));
        v->bass = follow(v->bass, 0.0f, 16.0f);
        if (force > .12f) {
            uint32_t before = v->roll;
            v->roll += (uint32_t)((8.0f + 9.0f * force + .8f * vib) * (STEP * HZ_PHASE));
            if (v->roll < before) {
                float stroke = force * (.62f + .30f * (float)(v->d >> 24) * (1.0f / 255.0f));
                if (v->body < stroke) v->body = .4f * v->body + .6f * stroke;
                if (v->hit < stroke) v->hit = stroke * .8f;
                v->bass = stroke * .55f;
            }
        } else v->roll = 0x80000000u;
        step *= 1.0f + .030f * vel * v->hit * v->hit;  /* the skin is tighter while it swings far */
        float ring = .66f * v->body, fifth = .36f * v->body, high = (.22f + .66f * tone) * v->hit;
        float knock = (.9f + 1.1f * tone) * v->bass / 32768.0f, thud = v->band;
        uint32_t a = v->a, b = v->b, c = v->c, d = v->d, e = v->e;
        uint32_t dd = (uint32_t)(step * 1.502f), de = (uint32_t)(step * 1.991f), df = (uint32_t)(step * 2.443f);
        da = (uint32_t)step;
        for (int j = 0; j < STEP; j++) {
            a += da; b += dd; c += de; e += df;
            d = d * 1664525u + 1013904223u;
            thud += .09f * ((float)((int32_t)(d >> 16) - 32768) * knock - thud);
            raw[j] = ring * wave(sinus, a) + fifth * wave(sinus, b) + high * (wave(sinus, c) + .7f * wave(sinus, e)) + thud;
        }
        v->a = a; v->b = b; v->c = c; v->d = d; v->e = e; v->band = thud;
    } else if (patch == DUST) {
        /* A worn piano: two strings that beat, a stretched fourth partial, the hammer's thud,
         * and a tone that dulls while it rings. High notes die sooner. */
        v->body = follow(v->body, 0.0f, 620.0f + 880000.0f / (hz + 170.0f));
        v->bass = follow(v->bass, 0.0f, 11.0f);
        const int16_t *table = hammer[clampi((v->key.note - 24) / 6, 0, HAMMERS - 1)];
        float apart = .00055f + .00035f * (float)((v->key.note * 11) % 5);
        float w = (260.0f + 1.5f * hz + 900.0f * tone + vel * vel * v->hit * (1300.0f + 8200.0f * tone))
                  * (6.2831853f / 44100.0f);
        float color = w / (1.0f + w), low = v->low, thud = v->band;
        float ping = hz < 2900.0f ? .13f * vel * v->hit * v->hit / 32768.0f : 0.0f;
        float knock = (.52f * vel * v->bass + .0028f * v->body) / 32768.0f;
        const float unit = 1.0f / (256.0f * 32768.0f);
        uint32_t a = v->a, b = v->b, c = v->c, d = v->d, dd = (uint32_t)(step * 4.031f);
        da = (uint32_t)(step * (1.0f - apart));
        db = (uint32_t)(step * (1.0f + apart));
        for (int j = 0; j < STEP; j++) {
            a += da; b += db; c += dd;
            d = d * 1664525u + 1013904223u;
            low += color * (unit * (float)(236 * read_wave(table, a) + 128 * read_wave(table, b)) - low);
            thud += .11f * ((float)((int32_t)(d >> 16) - 32768) * knock - thud);
            raw[j] = low + thud + ping * (float)read_wave(sinus, c);
        }
        v->a = a; v->b = b; v->c = c; v->d = d; v->low = low; v->band = thud;
    } else {
        /* Two detuned ranks. Mix a moving pulse into the second saw, send
         * both through a high-pass and resonant low-pass, then restore a
         * clean sine fundamental beneath the moving filter. */
        const int16_t *table = saw[v->key.note / 4];
        float opening = .16f + .47f * swell + .74f * force
                        + v->bloom * (.23f + vel * (.28f + .69f * v->hit));
        float sweep = (patch == NIGHT ? 1050.0f : patch == HORN ? 2150.0f : patch == REED ? 1500.0f : patch == WORLD ? 1650.0f : 2250.0f)
                      * (.14f + 2.75f * tone * tone);
        float cutoff = 130.0f + .92f * hz + opening * opening * sweep;
        if (cutoff > 10500.0f) cutoff = 10500.0f;
        float g = cutoff * (3.14159265f / 44100.0f);
        g *= 1.0f + g * g * (.33333f + .16f * g * g);
        float damping = patch == HORN ? .78f : patch == NIGHT ? .94f : patch == REED ? .70f : .87f;
        float a1 = 1.0f / (1.0f + g * (g + damping)), a2 = g * a1, a3 = g * a2;
        float high = .0054f + hz * .000026f;
        uint32_t pulse = (uint32_t)((.39f + .07f * drift + .037f * v->bloom) * 4294967296.0f);
        int32_t reed = patch == HORN ? 102 : patch == REED ? 150 : 56;
        if (patch == REED) pulse = 0x7a000000u + (uint32_t)(drift * 60000000.0f);        /* nearly a square: a hollow pipe */
        if (patch == WORLD) db *= 2u;                  /* the second rank is an octave higher */
        /* Unequal ranks: equal ones cancel the fundamental as they drift. */
        int32_t first = patch == HORN ? 220 : patch == REED ? 176 : 189, second = patch == HORN ? 77 : patch == REED ? 20 : patch == WORLD ? 78 : 108;   /* Q8 */
        int32_t sine = patch == NIGHT ? 54 : 36, sub = patch == NIGHT ? 49 : 0;
        const float unit = 1.0f / (256.0f * 32768.0f);
        uint32_t a = v->a, b = v->b, d = v->d;
        float hp = v->hp, band = v->band, low = v->low;
        uint32_t dd = dc >> 1;
        if (patch == WORLD) {                          /* lean on the brass and a choir stands up behind it */
            const int16_t *choir = v->choir;           /* it comes in once its waveform is in RAM */
            int here = choir >= s->table[0] && choir < s->table[TABLES - 1] + TABLE;
            v->bass = follow(v->bass, here ? 1.0f : 0.0f, 24.0f);
            if (!here) choir = table;
            int32_t sing = (int32_t)(256.0f * v->bass * (.14f + .30f * tone * force + .62f * force));
            uint32_t c = v->c;
            dc = (uint32_t)(step * (1.0f + .0022f * vib));
            for (int j = 0; j < STEP; j++) {
                a += da; b += db; c += dc;
                float x = unit * (float)(first * read_wave(table, a) + second * read_wave(table, b));
                hp += high * (x - hp);
                float error = x - hp - low;
                float bp = a1 * band + a2 * error;
                float lp = low + a2 * band + a3 * error;
                band = 2.0f * bp - band;
                low = 2.0f * lp - low;
                raw[j] = lp + unit * (float)(sine * read_wave(sinus, a) + sing * read_wave(choir, c));
            }
            v->c = c;
        } else for (int j = 0; j < STEP; j++) {
            a += da; b += db; d += dd;
            float x = unit * (float)(first * read_wave(table, a) + second * read_wave(table, b)
                                     - reed * read_wave(table, a + pulse));
            hp += high * (x - hp);
            float error = x - hp - low;
            float bp = a1 * band + a2 * error;
            float lp = low + a2 * band + a3 * error;
            band = 2.0f * bp - band;
            low = 2.0f * lp - low;
            int32_t clean = sine * read_wave(sinus, a);
            if (sub) clean += sub * read_wave(sinus, d);
            raw[j] = lp + unit * (float)clean;
        }
        v->a = a; v->b = b; v->d = d; v->hp = hp; v->band = band; v->low = low;
        if (patch == REED) {                           /* the pipe: one resonance that stays where it is, and breath */
            float air = (.020f + .050f * force + .08f * v->onset) / 32768.0f;
            const float w = 1120.0f * 3.14159265f / 44100.0f, h1 = 1.0f / (1.0f + w * (w + .34f)), h2 = w * h1, h3 = w * h2;
            uint32_t e = v->e | 1u;
            float body = v->body, bass = v->bass;
            for (int j = 0; j < STEP; j++) {
                e = e * 1664525u + 1013904223u;
                float x = raw[j] + (float)((int32_t)e >> 16) * air, error2 = x - bass;
                float bp = h1 * body + h2 * error2, lp = bass + h2 * body + h3 * error2;
                body = 2.0f * bp - body;
                bass = 2.0f * lp - bass;
                raw[j] = .62f * raw[j] + .46f * bp;
            }
            v->e = e;
            v->body = body;
            v->bass = bass;
        }
    }
    float to_l = 1.0f - v->pan, to_r = 1.0f + v->pan, fade = v->fade, value = 0.0f;
    for (int j = 0; j < STEP; j++) {
        amp += d_amp;
        value = raw[j] * amp + fade;
        fade *= .978f;
        l[j] += value * to_l;
        r[j] += value * to_r;
    }
    v->fade = fade;
    v->previous = value;
}

/* The deep hit that opens a film: a falling sine under a burst of dark noise. */
static void render_boom(Synth *s, const Player *p, float *l, float *r)
{
    if (s->boom_seen != p->boom) {
        s->boom_seen = p->boom;
        s->boom = s->thud = s->fall = 1.0f;
        s->boom_phase = 0;
        s->deep = .70f + .60f * (float)p->strike * (1.0f / 26.0f);
    }
    if (s->boom < .0008f) return;
    s->boom = follow(s->boom, 0.0f, 760.0f);
    s->fall = follow(s->fall, 0.0f, 95.0f);
    s->thud = follow(s->thud, 0.0f, 210.0f);
    uint32_t step = (uint32_t)((37.0f + 62.0f * s->fall * s->fall) * s->deep * HZ_PHASE);
    float tone = .92f * s->boom * (1.0f - .55f * s->fall * s->fall), dust = 1.5f * s->thud / 32768.0f;
    for (int j = 0; j < STEP; j++) {
        s->seed = s->seed * 1664525u + 1013904223u;
        s->boom_phase += step;
        s->rumble += .045f * ((float)((int32_t)(s->seed >> 16) - 32768) * dust - s->rumble);
        float x = tone * wave(sinus, s->boom_phase) + s->rumble;
        l[j] += x;
        r[j] += x;
    }
}

/* Unity slope up to the knee; bounded even with a full chord at maximum swell. */
static int32_t sample_out(float x)
{
    float peak = x < 0.0f ? -x : x;
    if (peak > .64f) {
        float over = peak - .64f;
        peak = .64f + over / (1.0f + 3.0f * over);
        x = x < 0.0f ? -peak : peak;
    }
    return (int32_t)(x * 32767.0f);
}

/* Frames come in multiples of STEP (256 on the FM-1). */
static void render(Synth *s, Space *space, const Player *p, int32_t *out, uint32_t frames)
{
    sync_voices(s, p);
    move_table(s);
    shape_mouth(s);
    for (uint32_t t = 0; t < frames; t += STEP) {
        float left[STEP] = {0}, right[STEP] = {0};
        for (int k = 0; k < KNOBS; k++)
            s->knob[k] = follow(s->knob[k], (float)p->knob[k] * .01f, 26.0f);
        s->mix = follow(s->mix, (float)p->section * .5f, 253.0f);
        s->bend = follow(s->bend, (float)p->ribbon + (float)p->bend / 4096.0f,
                         p->ribbon ? 55.0f : 85.0f);
        s->wow += (uint32_t)(.57f * (STEP * HZ_PHASE));
        s->flutter += (uint32_t)(6.7f * (STEP * HZ_PHASE));
        s->wobble = .046f * wave(sinus, s->wow) + .021f * wave(sinus, s->wow * 3u + 900000000u) + .010f * wave(sinus, s->flutter);
        for (int i = 0; i < LIVE_COUNT; i++) render_voice(&s->live[i], s, p, left, right);
        for (int i = 0; i < SOLOS; i++) render_voice(&s->solo[i], s, p, left, right);
        for (int i = 0; i < BED_VOICES; i++) render_voice(&s->bed[i], s, p, left, right);
        int begins = tick(&s->pulse, p, s->seed >> 9);
        if (begins && p->turning) chord_now(&s->now, &s->pulse, p);
        render_pulse(&s->pulse, p, &s->now, begins, left, right);
        render_boom(s, p, left, right);
        modulate(space);
        static const uint8_t SIXTEENTHS[TIMES] = {1, 2, 3, 4, 6, 8};
        float hall = s->knob[HALL], again = (float)p->fx[REPEATS] * .01f;
        float feedback = .273f + .050f * hall + .014f * hall * hall * hall * hall;
        Tape tape = {p->echo ? 1.0f : 0.0f, (float)p->fx[ECHO] * .02f, s->pulse.length * (float)SIXTEENTHS[p->fx[TIME] % TIMES],
                     again < .4f ? .06f + .9f * again : .42f + .71f * (again - .4f)};
        while (tape.length > (float)(TAPE - 8)) tape.length *= .5f;
        float out_l[STEP] = {0}, out_r[STEP] = {0};
        render_weather(&s->weather, p, out_l, out_r);
        for (int j = 0; j < STEP; j++) {
            space_tick(space, left + j, right + j, hall, feedback, &tape);
            *out++ = sample_out(.56f * left[j] + out_l[j]);
            *out++ = sample_out(.56f * right[j] + out_r[j]);
        }
    }
}
