/* SPDX-License-Identifier: GPL-3.0-only */
/* The scale: a key note and one of 24 ladders of tones. It lights the keys, it can move every key
 * onto itself, it gives one finger a whole chord that belongs to it, and it fills the chord book
 * with a progression. And what a chord is called. */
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
    {0x56b, 0x56b, 1, "locrian"},                      /* 1 b2 b3 4 b5 b6 b7 */
    {0x9b5, 0x9b5, 8, "harmonic major"},               /* 1 2 3 4 5 b6 7 */
    {0x6d5, 0x6d5, 5, "acoustic"},                     /* 1 2 3 #4 5 6 b7 */
    {0x6cd, 0x6cd, 10, "romanian minor"},              /* 1 2 b3 #4 5 6 b7 */
    {0xb6d, 0xb6d, 3, "diminished"},                   /* 1 2 b3 4 b5 b6 6 7: eight tones */
    {0x4a5, 0x6ad, 10, "egyptian"},                    /* 1 2 4 5 b7; its chords are those of dorian */
    {0x4a3, 0x5ab, 8, "insen"},                        /* 1 b2 4 5 b7; of phrygian */
    {0x18b, 0x5ab, 8, "pelog"},                        /* 1 b2 b3 5 b6; of phrygian */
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

/* A whole chord on one note, built from the tones of the scale. A note outside the scale borrows
 * a major chord. The root is low and the rest lies open. Returns how many notes it has. */
static uint8_t build_chord(const Player *p, int note, uint8_t *chord)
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
        {3, 6, 9},                                     /* fourths, one on the other: fourth, seventh, third */
        {6, 9, 12},                                    /* thirteenths: seventh, third, sixth */
        {5, 8, 9},                                     /* six nine: sixth, ninth, third */
        {7, 14, 0},                                    /* octaves: the note itself and nothing else */
    };
    uint32_t tones = SCALES[p->scale[MODE]].chords;
    int root = 45 + (note + 120 - 45) % 12, at = (note - p->scale[TONIC] + 120) % 12, count = 1;
    if (!(tones >> at & 1u)) tones = SCALES[0].tones, at = 0;
    chord[0] = (uint8_t)root;
    for (int i = 0; i < 3; i++) {
        int place = PLACE[p->own[KIND]][i];
        chord[i + 1] = place ? (uint8_t)(root + 12 * (place / 7) + climb(tones, at, place % 7)) : 0;
        count += place != 0;
    }
    return (uint8_t)count;
}

/* PLAY held, and one key: that chord is kept. */
static void find_chord(Player *p, int note) { p->count = build_chord(p, note, p->chord); }

/* Books that are made already: the steps of the scale that their chords stand on. They are built
 * from the scale and the kind of chord, so they change when those do. */
static const char *const READY_STEPS[READIES + 1] = {"", "1564", "1645", "6415", "14", "12", "1767", "1637", "1765", "2516", "4536",
                                                     "15634145", "14736251"};
static void ready_book(Player *p)
{
    const char *steps = READY_STEPS[p->turns[READY]];
    for (p->pages = 0; steps[p->pages]; p->pages++) {
        Chord *c = &p->book[p->pages];
        c->count = build_chord(p, p->scale[TONIC] + climb(SCALES[p->scale[MODE]].chords, 0, steps[p->pages] - '1'), c->note);
    }
}

/* The name of a note in this key. Flat keys have flats. A step that the scale raises is a sharp.
 * Outside the scale it is a flat, but for the raised fourth: Bb and F# in C, not A# and Gb.
 * Six sharps are as many as six flats: there the key note decides, Eb minor but B lydian. */
static const char *note_name(const Player *p, int note)
{
    static const char *const NAME[2][12] = {{"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"},
                                            {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}};
    const Scale *s = &SCALES[p->scale[MODE]];
    int pitch = (note % 12 + 12) % 12, major = (p->scale[TONIC] + s->major) % 12, at = (pitch - major + 12) % 12;
    int flats = 0x52a >> (major == 6 ? p->scale[TONIC] : major) & 1;        /* F, Bb, Eb, Ab and Db major, and what shares their flats */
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
        {0x429, "minor 11"}, {0x431, "11"}, {0x831, "major 11"}, {0x851, "major 7 #11"}, {0x4a1, "7 sus4"},
        {0xa11, "major 13"}, {0x611, "13"}, {0x609, "minor 13"}, {0x509, "minor 7 b13"}, {0x511, "7 b13"},
        {0x829, "minor major 11"}, {0x051, "major b5"},
        {0x215, "6/9"}, {0x20d, "minor 6/9"}, {0x001, "octaves"},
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
    for (int root = 0; root < c->count && c->count > 1; root++) {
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
    uint32_t said = 0;
    for (int i = 0; i < c->count; i++) {
        if (said >> c->note[i] % 12 & 1u) continue;        /* each tone once, whatever its octave */
        if (said) out = spell(out, end, " ");
        out = spell(out, end, note_name(p, c->note[i]));
        said |= 1u << c->note[i] % 12;
    }
}
