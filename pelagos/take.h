/* SPDX-License-Identifier: GPL-3.0-only */
/* The take: what REC keeps. A loop of up to four layers, each with the sound it was played on and
 * the pressure of every note. With the clock running it counts in bars and stays with the tempo;
 * without one it is as long as you make it.
 *
 * A take remembers the chord under each note. When another chord sounds there later, the note
 * moves with the root and settles on the nearest tone that fits. */
#pragma once

enum { TAKE_NOTES = 84, TAKE_LAYERS = 4, TAKE_CHORDS = 16, TAKE_VOICES = 6, CURVE = 16 };
enum { TAKE_LEVEL, TAKE_FOLLOWS };                      /* its knobs: hold REC */
enum { IDLE, ARMED, ROLLING };
/* Time is counted in 1/32 of a sixteenth by the clock, or in 4 ms without one. */
enum { UNITS = 32, BAR = 16 * UNITS, TAKE_LONGEST = 32 * BAR - 1, SHORTEST = 16, LATE = 40 };
enum { AGAIN = 10 * UNITS };                            /* another machine's clock may pull ours back by eight steps, not more */

typedef struct {
    int32_t at;
    uint16_t length, stride;                            /* stride: the time between two points of the curve; 0: five points in all */
    uint8_t note, velocity, patch, on, layer, press[CURVE];
} TakeNote;                                             /* length 0: the key is still down */

typedef struct {
    TakeNote note[TAKE_NOTES];
    uint16_t harmony[TAKE_CHORDS];                      /* root << 12 | pitch classes; the first is "no chord" */
    int32_t knob[4], length, origin, before, furthest, turned_at;
    uint32_t seen, chord, chord_was;                    /* the newest key heard; the harmony now and just before */
    uint8_t count, layers, timed, rec, resting, silenced, full, muted;                 /* muted: a bit for each layer */
    int8_t key;                                         /* the book's transposition when it was played */
    struct { uint32_t serial; int32_t began; uint8_t note; } open[LIVE_COUNT];
    struct { int32_t began; uint8_t note; } live[TAKE_VOICES];         /* 0, or a note + 1 */
} Take;

static uint32_t harmony_of(const Chord *c)
{
    uint32_t classes = 0;
    for (int i = 0; i < c->count; i++) classes |= 1u << c->note[i] % 12;
    return c->count ? (uint32_t)(c->note[0] % 12) << 12 | classes : 0u;
}

static int32_t inside(int32_t at, int32_t length)
{
    at %= length;
    return at < 0 ? at + length : at;
}

static void take_quiet(Take *t, Player *p)
{
    for (int v = 0; v < TAKE_VOICES; v++) {
        if (t->live[v].note) key_change(p, (uint8_t)(TAKE_ID + v), 0, 0);
        t->live[v].note = 0;
    }
}

static void take_empty(Take *t)
{
    t->count = t->layers = t->timed = t->rec = t->resting = t->full = t->muted = 0;
    t->length = 0;
    memset(t->harmony, 0, sizeof t->harmony);
    memset(t->open, 0, sizeof t->open);
}

/* Take away the newest layer, or what is being recorded. */
static void take_erase(Take *t, Player *p)
{
    int from = 0, layer = t->rec == ROLLING ? t->layers + 1 : t->layers;
    take_quiet(t, p);
    while (from < t->count && t->note[from].layer < layer) from++;     /* layers follow each other */
    t->count = (uint8_t)from;
    if (t->rec != ROLLING && t->layers) t->muted &= (uint8_t)~(1u << --t->layers);
    t->rec = IDLE;
    memset(t->open, 0, sizeof t->open);                 /* keys that are still down belong to nothing now */
    if (!t->layers) take_empty(t);
}

static int32_t take_clock(const Take *t, int32_t clock, uint32_t ms) { return t->timed ? clock : (int32_t)(ms / 4u); }

/* The end of a layer; for the first one also the length of the loop, in whole bars by the clock. */
static void take_close(Take *t, const Player *p, int32_t now)
{
    if (t->rec != ROLLING) { t->rec = IDLE; return; }
    if (now < 0) now = t->before;
    if (!t->layers) {
        int32_t unit = p->turning && p->pages ? BAR * p->turns[BARS] : BAR, length = now - t->origin;
        if (t->timed) length = (length + unit / 2) / unit * unit, length = length < unit ? unit : length;
        else if (length < 125) length = 125;
        while (length > TAKE_LONGEST + 1) length -= t->timed ? unit : length - TAKE_LONGEST;
        t->length = length;
        int32_t first = t->origin + length;             /* on time, or a little late; never a whole bar at once */
        t->before = now - LATE > first ? now - LATE : now < first ? now : first;
    }
    for (int i = 0; i < LIVE_COUNT; i++) {
        if (!t->open[i].serial) continue;
        t->note[t->open[i].note].length = (uint16_t)clampi(now - t->open[i].began, SHORTEST, TAKE_LONGEST);
        t->open[i].serial = 0;
    }
    for (int i = 0; i < t->count; i++) {
        TakeNote *n = &t->note[i];
        n->at = inside(n->at, t->length);
        if (n->length > t->length - 2) n->length = (uint16_t)(t->length - 2);
    }
    t->layers++;
    t->rec = IDLE;
}

/* REC, with the time at which it went down. Returns 1 if there is room to record. */
static int take_rec(Take *t, const Player *p, int32_t clock, uint32_t ms)
{
    t->full = 0;
    if (t->rec) { take_close(t, p, take_clock(t, clock, ms)); return 1; }
    if (t->layers >= TAKE_LAYERS || t->count >= TAKE_NOTES) return 0;
    t->rec = ARMED;
    t->resting = 0;
    t->seen = p->serial;                                /* keys that are down already do not count */
    return 1;
}

static uint8_t remember_harmony(Take *t, uint32_t now)
{
    for (uint32_t i = 0; i < TAKE_CHORDS; i++) {
        if (t->harmony[i] == now) return (uint8_t)i;
        if (i && !t->harmony[i]) { t->harmony[i] = (uint16_t)now; return (uint8_t)i; }
    }
    return 0;                                           /* no room: this note will not move */
}

static void hear(Take *t, const Player *p, int32_t clock, uint32_t ms)
{
    for (int i = 0; i < LIVE_COUNT; i++) {              /* new keys, in the order they went down */
        const Key *k = 0;
        for (int j = 0; j < LIVE_COUNT; j++) {
            const Key *one = &p->key[j];
            if (one->down && by_hand(one) && one->serial > t->seen && (!k || one->serial < k->serial)) k = one;
        }
        if (!k) break;
        t->seen = k->serial;
        if (t->rec == ARMED && !t->layers) {            /* the first note starts the loop */
            t->timed = clock >= 0;
            int32_t now = take_clock(t, clock, ms);
            t->origin = t->timed ? (now + BAR / 2) / BAR * BAR : now;
            t->before = t->furthest = now;
            t->key = (int8_t)p->turns[TRANSPOSE];
        }
        t->rec = ROLLING;
        int32_t now = take_clock(t, clock, ms);
        if (t->count >= TAKE_NOTES || now < 0) { t->full = now >= 0; return; }
        for (int j = 0; j < LIVE_COUNT; j++) {
            if (t->open[j].serial) continue;
            t->open[j].serial = k->serial;
            t->open[j].began = now;
            t->open[j].note = t->count;
            break;
        }
        TakeNote *n = &t->note[t->count++];
        *n = (TakeNote){.at = t->layers ? inside(now - t->origin, t->length) : now - t->origin, .stride = 8, .note = k->note,
                        .velocity = k->velocity, .patch = k->patch, .on = remember_harmony(t, t->chord), .layer = (uint8_t)(t->layers + 1)};
    }
    int32_t now = take_clock(t, clock, ms);
    if (now < 0) return;
    for (int i = 0; i < LIVE_COUNT; i++) {              /* the pressure, until the note ends or its voice goes */
        if (!t->open[i].serial) continue;
        const Key *k = 0;
        for (int j = 0; j < LIVE_COUNT; j++) if (p->key[j].serial == t->open[i].serial) k = &p->key[j];
        TakeNote *n = &t->note[t->open[i].note];
        int32_t age = now > t->open[i].began ? now - t->open[i].began : 0;
        if (!k || !k->active) {
            n->length = (uint16_t)clampi(age, SHORTEST, TAKE_LONGEST);
            t->open[i].serial = 0;
            continue;
        }
        while (age / n->stride >= CURVE) {              /* full: keep every other point, twice as far apart */
            for (int j = 0; j < CURVE / 2; j++) n->press[j] = n->press[2 * j];
            n->stride = (uint16_t)(n->stride * 2u);
        }
        for (int j = age / n->stride; j < CURVE; j++) n->press[j] = k->touch;     /* and so on, until we know better */
    }
}

static int pressed_then(const TakeNote *n, int32_t age)
{
    if (!n->stride) {                                   /* out of the flash */
        int32_t at = age * 1024 / n->length, k = at >> 8;
        return k > 3 ? n->press[4] : n->press[k] + (n->press[k + 1] - n->press[k]) * (at & 255) / 256;
    }
    int i = age / n->stride, part = age % n->stride;
    if (i >= CURVE - 1) return n->press[CURVE - 1];
    return n->press[i] + (n->press[i + 1] - n->press[i]) * part / n->stride;
}

/* The pitch of a note that was due at DUE, over the chord that sounded then. */
static int take_pitch(const Take *t, const TakeNote *n, const Player *p, int32_t due)
{
    uint32_t was = t->harmony[n->on], now = due < t->turned_at ? t->chord_was : t->chord;
    if (!t->knob[TAKE_FOLLOWS] || !was || !now || was == now) return n->note;
    /* The shortest way from root to root; the key of the book is added to it, so that the tune keeps its shape. */
    int shift = p->turning ? p->turns[TRANSPOSE] : t->key, up = shift - t->key, move = ((int)(now >> 12) - (int)(was >> 12) - up + 36) % 12;
    if (move > 6) move -= 12;
    move += up;
    if (was >> (n->note % 12) & 1u) return nearest(n->note + move, now & 0xfffu);
    uint32_t scale = now & 0xfffu;                      /* a passing note: the key of the book, and of the take itself */
    for (int i = 0; i < (p->turning ? p->pages : 0); i++)
        for (int j = 0; j < p->book[i].count; j++) scale |= 1u << (p->book[i].note[j] + 12 + shift) % 12;
    for (int i = 0; i < t->count; i++) scale |= 1u << (t->note[i].note + 24 + shift - t->key) % 12;
    if (p->scale[GUIDE]) scale = (now & 0xfffu) | scale_tones(p);     /* with the guide on: the scale, and the chord */
    return nearest(n->note + move, scale);
}

/* Every pass of the main loop. CLOCK is the time in units since the clock started, or -1. */
static void take_pass(Take *t, Player *p, const Chord *c, int32_t clock, uint32_t ms)
{
    if (t->silenced != p->silenced) {                   /* MIDI's "all notes off" */
        t->silenced = p->silenced;
        if (t->rec) take_erase(t, p);
        t->resting = t->layers != 0;
    }
    int32_t now = take_clock(t, clock, ms);
    uint32_t chord = harmony_of(c);
    if (chord != t->chord) {                            /* the book turns on the bar line, a hand at any time */
        t->chord_was = t->chord;
        t->chord = chord;
        t->turned_at = t->timed && p->turning && now >= 0 && now % BAR < LATE ? now - now % BAR : now;
    }
    if (now >= 0 && now + AGAIN < t->furthest && (t->layers || t->rec == ROLLING)) {     /* the clock began again */
        for (int i = 0; i < LIVE_COUNT; i++) t->open[i].began += now - t->furthest;
        if (t->rec == ROLLING && !t->layers) t->origin += now - t->furthest;
        else t->origin = 0, t->before = 0;
        t->furthest = now;
    }
    if (t->rec) hear(t, p, clock, ms);
    now = take_clock(t, clock, ms);
    p->timed = t->timed && !t->resting;
    if (t->resting || now < 0 || !(t->layers || t->rec == ROLLING)) {
        take_quiet(t, p);
        t->before = -1;
        return;
    }
    if (now > t->furthest) t->furthest = now;
    if (t->rec == ROLLING && !t->layers && now - t->origin >= TAKE_LONGEST) t->full = 1;
    if (t->full && t->rec) take_close(t, p, now);       /* no more room: it plays what it has */
    if (!t->layers) { t->before = now; return; }

    for (int v = 0; v < TAKE_VOICES; v++) {
        if (!t->live[v].note) continue;
        const TakeNote *n = &t->note[t->live[v].note - 1];
        int32_t age = now - t->live[v].began;
        if (age < 0 || age >= n->length || t->muted >> (n->layer - 1) & 1u) {
            key_change(p, (uint8_t)(TAKE_ID + v), 0, 0);
            t->live[v].note = 0;
        } else touch_key(p, (uint8_t)(TAKE_ID + v), (uint8_t)pressed_then(n, age));
    }
    if (t->before < 0 || now - t->before > BAR) t->before = now - 1;
    int32_t start = t->before, from = inside(start - t->origin, t->length), span = now - start;
    if (span > 0) t->before = now;
    for (int i = 0; i < t->count && span > 0; i++) {
        const TakeNote *n = &t->note[i];
        int32_t in = inside(n->at - from, t->length);
        if (in >= span || !n->length || t->muted >> (n->layer - 1) & 1u) continue;
        int pick = 0;
        for (int v = 0; v < TAKE_VOICES; v++) {
            if (!t->live[v].note) { pick = v; break; }
            if (t->live[v].began < t->live[pick].began) pick = v;
        }
        uint32_t serial = p->serial;
        key_start(p, (uint8_t)(TAKE_ID + pick), (uint8_t)clampi(take_pitch(t, n, p, start + in), 0, 127), n->velocity, n->patch);
        if (p->serial == serial) continue;              /* every voice is in somebody's hands */
        t->live[pick].note = (uint8_t)(i + 1);
        t->live[pick].began = now;
    }
    for (int k = 0; k < LIVE_COUNT; k++) if (by_take(&p->key[k])) p->key[k].loud = (uint8_t)t->knob[TAKE_LEVEL];
}

/* ---- in the flash: eight bytes a note. The curve of its pressure keeps five points. */
typedef struct {
    uint8_t version, flags, level, count, layers;       /* version 0: no take */
    int8_t key;
    uint16_t length, harmony[TAKE_CHORDS];
    uint32_t note[TAKE_NOTES][2];
} Packed;

static void take_pack(const Take *t, Packed *to)
{
    memset(to, 0, sizeof *to);
    if (!t->layers) return;
    to->version = 1;
    to->flags = (uint8_t)(t->timed | t->resting << 1 | (t->knob[TAKE_FOLLOWS] != 0) << 2 | t->muted << 3);
    to->level = (uint8_t)t->knob[TAKE_LEVEL];
    to->layers = t->layers;
    to->key = t->key;
    to->length = (uint16_t)(t->length - 1);
    memcpy(to->harmony, t->harmony, sizeof to->harmony);
    for (int i = 0; i < t->count && t->note[i].layer <= t->layers; i++) {
        const TakeNote *n = &t->note[i];
        int length = clampi(n->length, SHORTEST, 4095);
        uint32_t curve = 0;
        for (int j = 0; j < 5; j++) curve |= (uint32_t)(((n->stride ? pressed_then(n, (length - 1) * j / 4) : n->press[j]) * 7 + 63) / 127) << 3 * j;
        to->note[i][0] = (uint32_t)n->at | (uint32_t)n->note << 14 | (uint32_t)n->patch << 21 | (uint32_t)n->on << 25 | (uint32_t)(n->layer - 1) << 29;
        to->note[i][1] = (uint32_t)length | (uint32_t)(n->velocity >> 2) << 12 | curve << 17;
        to->count = (uint8_t)(i + 1);
    }
}

static int take_unpack(Take *t, const Packed *from)
{
    take_empty(t);
    if (from->version != 1u || !from->layers || from->layers > TAKE_LAYERS || from->count > TAKE_NOTES || from->length < 124u) return 0;
    t->timed = from->flags & 1u;
    t->resting = from->flags >> 1 & 1u;
    t->muted = from->flags >> 3 & 15u;
    t->knob[TAKE_FOLLOWS] = from->flags >> 2 & 1u;
    t->knob[TAKE_LEVEL] = clampi(from->level, 0, 100);
    t->count = from->count;
    t->layers = from->layers;
    t->key = (int8_t)clampi(from->key, -6, 6);
    t->length = clampi(from->length + 1, 125, TAKE_LONGEST + 1);
    t->origin = 0;
    t->before = t->furthest = -1;
    memcpy(t->harmony, from->harmony, sizeof t->harmony);
    for (int i = 0; i < t->count; i++) {
        uint32_t a = from->note[i][0], b = from->note[i][1];
        int length = clampi((int)(b & 4095u), SHORTEST, t->length - 2);
        TakeNote *n = &t->note[i];
        *n = (TakeNote){.at = (int32_t)(a & 16383u) % t->length, .length = (uint16_t)length,
                        .note = a >> 14 & 127u, .velocity = (uint8_t)((b >> 12 & 31u) * 4u + 3u), .patch = (uint8_t)((a >> 21 & 15u) % PATCHES),
                        .on = a >> 25 & 15u, .layer = (uint8_t)((a >> 29 & 3u) + 1u)};
        for (int j = 0; j < 5; j++) n->press[j] = (uint8_t)((b >> (17 + 3 * j) & 7u) * 127u / 7u);
        if (n->layer > t->layers || (i && n->layer < n[-1].layer)) { t->count = (uint8_t)i; break; }        /* damaged: keep what is whole */
    }
    return 1;
}
