/* SPDX-License-Identifier: GPL-3.0-only */
/* The scale: a key note and one of sixteen ladders of tones. It lights the keys, it can move every
 * key onto itself, and it gives one finger a whole chord that belongs to it. And what a chord is
 * called. */
#pragma once

typedef struct {
    uint16_t tones, chords;            /* a bit for each semitone above the key note; chords are built from the second set */
    uint8_t major;                     /* the major key with the same sharps or flats: semitones above the key note */
    const char *name;
} Scale;
static const Scale SCALES[MODES] = {
    {0xab5, 0xab5, 0, "major"},                        /* 1 2 3 4 5 6 7 */
    {0x5ad, 0x5ad, 3, "minor"},                        /* 1 2 b3 4 5 b6 b7 */
    {0x6ad, 0x6ad, 10, "dorian"},                      /* 1 2 b3 4 5 6 b7 */
    {0x5ab, 0x5ab, 8, "phrygian"},                     /* 1 b2 b3 4 5 b6 b7 */
    {0xad5, 0xad5, 7, "lydian"},                       /* 1 2 3 #4 5 6 7 */
    {0x6b5, 0x6b5, 5, "mixolydian"},                   /* 1 2 3 4 5 6 b7 */
    {0x9ad, 0x9ad, 3, "harmonic minor"},               /* 1 2 b3 4 5 b6 7 */
    {0xaad, 0xaad, 3, "melodic minor"},                /* 1 2 b3 4 5 6 7 */
    {0x295, 0xab5, 0, "pentatonic"},                   /* 1 2 3 5 6; its chords are those of major */
    {0x4a9, 0x5ad, 3, "minor pentatonic"},             /* 1 b3 4 5 b7; of minor */
    {0x4e9, 0x5ad, 3, "blues"},                        /* 1 b3 4 b5 5 b7; of minor */
    {0x5b3, 0x5b3, 8, "spanish"},                      /* 1 b2 3 4 5 b6 b7 */
    {0x9b3, 0x9b3, 8, "byzantine"},                    /* 1 b2 3 4 5 b6 7 */
    {0x9cd, 0x9cd, 3, "hungarian minor"},              /* 1 2 b3 #4 5 b6 7 */
    {0x18d, 0x5ad, 3, "japanese"},                     /* 1 2 b3 5 b6; of minor */
    {0x555, 0x555, 0, "whole tone"},                   /* 1 2 3 #4 #5 b7 */
};

/* The tones of the scale as pitch classes, a bit each. */
static uint32_t scale_tones(const Player *p)
{
    uint32_t tones = SCALES[p->scale[MODE]].tones;
    return (tones << p->scale[TONIC] | tones >> (12 - p->scale[TONIC])) & 0xfffu;
}

static int fits(const Player *p, int note) { return (int)(scale_tones(p) >> (note % 12 + 12) % 12 & 1u); }

/* What a key plays when every key has to fit: its own note, or the tone of the scale next to it. */
static int fit(const Player *p, int note)
{
    return p->scale[GUIDE] == FITTED ? clampi(nearest(note, scale_tones(p)), 0, 127) : note;
}

/* How far it is from the tone AT (semitones above the key note) to the one STEPS places up the ladder. */
static int climb(uint32_t tones, int at, int steps)
{
    int up = 0;
    while (steps) if (tones >> (at + ++up) % 12 & 1u) steps--;
    return up;
}

/* PLAY held, and one key: a whole chord for one finger, built on that key from the tones of the
 * scale. A key outside the scale borrows a major chord. The root is low and the rest lies open. */
static void find_chord(Player *p, int note)
{
    /* Places on the ladder above the root; 7 is the octave. Each kind has a root and these three. */
    static const uint8_t PLACE[KINDS][3] = {
        {4, 7, 9},                                     /* triads: fifth, octave, third */
        {4, 6, 9},                                     /* sevenths */
        {6, 8, 9},                                     /* ninths: seventh, ninth, third */
        {4, 7, 8},                                     /* sus 2 */
        {4, 7, 10},                                    /* sus 4 */
        {4, 5, 9},                                     /* sixths */
        {4, 8, 9},                                     /* add 9 */
        {4, 7, 11},                                    /* open fifths */
    };
    uint32_t tones = SCALES[p->scale[MODE]].chords;
    int root = 45 + (note + 120 - 45) % 12, at = (note - p->scale[TONIC] + 120) % 12;
    if (!(tones >> at & 1u)) tones = SCALES[0].tones, at = 0;
    p->chord[0] = (uint8_t)root;
    for (int i = 0; i < 3; i++) {
        int place = PLACE[p->own[KIND]][i];
        p->chord[i + 1] = (uint8_t)(root + (place < 7 ? climb(tones, at, place) : 12 + climb(tones, at, place - 7)));
    }
    p->count = 4;
}

/* The name of a note in this key. Flat keys have flats. A step that the scale raises is a sharp.
 * Outside the scale it is a flat, but for the raised fourth: Bb and F# in C, not A# and Gb. */
static const char *note_name(const Player *p, int note)
{
    static const char *const NAME[2][12] = {{"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"},
                                            {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}};
    const Scale *s = &SCALES[p->scale[MODE]];
    int pitch = (note % 12 + 12) % 12, major = (p->scale[TONIC] + s->major) % 12, at = (pitch - major + 12) % 12;
    int flats = 0x52a >> major & 1;                    /* F, Bb, Eb, Ab and Db major, and what shares their flats */
    int sharp = 0xab5 >> at & 1 ? !flats : s->chords >> (pitch - p->scale[TONIC] + 12) % 12 & 1 ? 1 : !flats && at == 6;
    return NAME[sharp][pitch];
}

static char *spell(char *to, const char *end, const char *text)
{
    while (*text && to < end) *to++ = *text++;
    *to = 0;
    return to;
}

/* "D harmonic minor" */
static void scale_name(const Player *p, char *out, int size)
{
    const char *end = out + size - 1;
    out = spell(out, end, note_name(p, p->scale[TONIC]));
    out = spell(out, end, " ");
    spell(out, end, SCALES[p->scale[MODE]].name);
}

/* What these tones above a root are called, or 0. A bit for each semitone above the root. */
static const char *chord_kind(uint32_t tones)
{
    static const struct { uint16_t tones; const char *name; } KNOWN[] = {
        {0x091, "major"}, {0x089, "minor"}, {0x049, "dim"}, {0x111, "aug"}, {0x085, "sus2"}, {0x0a1, "sus4"}, {0x081, "open fifth"},
        {0x891, "major 7"}, {0x491, "7"}, {0x489, "minor 7"}, {0x889, "minor major 7"}, {0x449, "minor 7 b5"}, {0x249, "dim 7"},
        {0x911, "major 7 #5"}, {0x291, "6"}, {0x289, "minor 6"}, {0x095, "add 9"}, {0x08d, "minor add 9"},
        {0x815, "major 9"}, {0x415, "9"}, {0x40d, "minor 9"}, {0x80d, "minor major 9"},            /* these, without their fifth */
        {0x811, "major 7"}, {0x411, "7"}, {0x409, "minor 7"}, {0x011, "major"}, {0x009, "minor"},
    };
    for (uint32_t i = 0; i < sizeof KNOWN / sizeof KNOWN[0]; i++) if (KNOWN[i].tones == tones) return KNOWN[i].name;
    return 0;
}

/* "D minor 7", or "F major / A" when another note than the root is the lowest. A chord without a
 * name is spelled out: "D E A". */
static void chord_name(const Player *p, const Chord *c, char *out, int size)
{
    const char *end = out + size - 1;
    out[0] = 0;
    for (int root = 0; root < c->count; root++) {
        uint32_t tones = 0;
        for (int i = 0; i < c->count; i++) tones |= 1u << (c->note[i] - c->note[root] + 120) % 12;
        const char *kind = chord_kind(tones);
        if (!kind) continue;
        out = spell(out, end, note_name(p, c->note[root]));
        out = spell(out, end, " ");
        out = spell(out, end, kind);
        if (root) out = spell(out, end, " / "), spell(out, end, note_name(p, c->note[0]));
        return;
    }
    for (int i = 0; i < c->count; i++) {
        if (i) out = spell(out, end, " ");
        out = spell(out, end, note_name(p, c->note[i]));
    }
}
