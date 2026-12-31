/* SPDX-License-Identifier: GPL-3.0-only */
/* What it plays when nobody does. It remembers the melody you played last: the top line, with its
 * rhythm and how hard you pressed. Left alone with a chord it takes a phrase out of that, moves it
 * onto the chord that sounds, and plays it a little slower and softer. */
#pragma once

enum { MEMORY = 24, PHRASE = 6, GHOST = 254 };          /* its keys are 254 and 255; MIDI ends at 154 */
typedef struct { uint8_t note, velocity, press; uint16_t gap, length; } Heard;
typedef struct {
    Heard heard[MEMORY], phrase[PHRASE];
    uint32_t count, seen, open, on_at, cluster;         /* what was heard; the note still sounding */
    uint32_t seed, due, step, began[2], ends[2];
    uint8_t size, next, live[2], press[2], stepped;
} Alone;

/* Until it has heard you: a rise of a fifth, a turn, a long way down. */
static const Heard OWN[8] = {{62, 70, 80, 2000, 900}, {69, 80, 110, 900, 1700}, {67, 62, 0, 1700, 420}, {65, 60, 0, 420, 420},
                             {64, 70, 90, 420, 1500}, {60, 60, 0, 1500, 500}, {62, 66, 70, 500, 800}, {57, 72, 100, 800, 1800}};

static void remember(Alone *h, const Player *p, uint32_t ms)
{
    for (;;) {
        const Key *k = 0;
        for (int i = 0; i < LIVE_COUNT; i++) {
            const Key *one = &p->key[i];
            if (!one->down || one->id >= GHOST) continue;
            if (one->serial == h->open) {
                Heard *last = &h->heard[(h->count - 1u) % MEMORY];
                last->length = (uint16_t)clampi((int)(ms - h->on_at), 90, 4000);
                if (one->touch > last->press) last->press = one->touch;
            }
            if (one->serial > h->seen && (!k || one->serial < k->serial)) k = one;
        }
        if (!k) return;
        h->seen = k->serial;
        uint32_t gap = h->count ? ms - h->on_at : 2400u;
        Heard *last = &h->heard[(h->count - 1u) % MEMORY];
        if (h->count && gap < 50u) {                    /* keys that go down together: the highest is the melody */
            h->cluster++;
            if (k->note > last->note) last->note = k->note, last->velocity = k->velocity, h->open = k->serial;
        } else {
            h->heard[h->count % MEMORY] = (Heard){k->note, k->velocity, 0, (uint16_t)clampi((int)gap, 90, 2400), 200};
            h->count++;
            h->cluster = 1;
            h->open = k->serial;
        }
        h->on_at = ms;
    }
}

/* PLAY and SEQ took the chord that was just played: it is not a melody. */
static void forget_chord(Alone *h)
{
    if (h->cluster > 1u && h->count) h->count--;
    h->cluster = h->open = 0;
}

static int nearest(int note, uint32_t classes)
{
    for (int d = 0; d < 7; d++) {
        if (classes >> ((note - d + 120) % 12) & 1u) return note - d;
        if (classes >> ((note + d) % 12) & 1u) return note + d;
    }
    return note;
}

static void compose(Alone *h, const Player *p, const Chord *c, float step_ms)
{
    const Heard *from = OWN;
    uint32_t n = 8, first = 0, chord = 0, scale = 0;
    for (int i = 0; i < c->count; i++) chord |= 1u << c->note[i] % 12;
    scale = chord | 1u << (c->note[0] + 2) % 12;
    for (int i = 0; i < (p->turning ? p->pages : 0); i++)
        for (int j = 0; j < p->book[i].count; j++) scale |= 1u << (p->book[i].note[j] + 12 + p->turns[TRANSPOSE]) % 12;
    if (h->count >= 4u) {
        from = h->heard;
        n = h->count < MEMORY ? h->count : MEMORY;
        first = h->count - n;
        for (uint32_t i = 0; i < n; i++) scale |= 1u << h->heard[i].note % 12;
    }
    uint32_t size = 3u + dice(&h->seed) % (PHRASE - 2u);
    if (size > n) size = n;
    first += dice(&h->seed) % (n - size + 1u);
    int low = p->patch == DRUM ? 38 : 57, high = p->patch == DRUM ? 57 : 84, centre = 0;
    for (uint32_t i = 0; i < size; i++) centre += from[(first + i) % (from == OWN ? 8u : MEMORY)].note;
    centre /= (int)size;
    int shift = 0, mirror = dice(&h->seed) % 4u == 0u;  /* now and then upside down, or an octave higher */
    while (centre + shift > high) shift -= 12;
    while (centre + shift < low) shift += 12;
    if (dice(&h->seed) % 5u == 0u && centre + shift + 12 <= high) shift += 12;
    float slow = 1.1f + (float)(dice(&h->seed) & 255u) * .002f;
    int start = from[first % (from == OWN ? 8u : MEMORY)].note, was = 0, was_there = 0;
    int home = nearest(start + shift, chord);
    for (uint32_t i = 0; i < size; i++) {
        const Heard *one = &from[(first + i) % (from == OWN ? 8u : MEMORY)];
        int last = i + 1u == size, away = mirror ? start - one->note : one->note - start;
        uint32_t classes = last || one->length > 600u ? chord : scale;      /* what is held has to fit the chord */
        int note = nearest(home + away, classes);
        if (i && note == was && one->note != was_there) {          /* the tune moved, so this moves too */
            int up = (one->note > was_there) != mirror;
            for (note = was + (up ? 1 : -1); !(classes >> ((note + 120) % 12) & 1u); ) note += up ? 1 : -1;
        }
        was = note;
        was_there = one->note;
        float gap = i ? (float)one->gap * slow : 0.0f, length = (float)one->length * slow;
        if (step_ms > 1.0f && i) {                      /* with the pulse: whole sixteenths, eighths if it can */
            int steps = (int)(gap / step_ms + .5f);
            if (steps > 2) steps = (steps + 1) & ~1;
            gap = (float)(steps < 1 ? 1 : steps);       /* counted in steps, not ms */
        }
        if (last) length = 1900.0f + (float)(dice(&h->seed) % 1700u);
        int press = one->press > 40 ? one->press : last || length > 900.0f ? 64 + (int)(dice(&h->seed) % 44u) : 0;
        h->phrase[i] = (Heard){(uint8_t)clampi(note, 24, 100), (uint8_t)clampi(38 + one->velocity * 3 / 8, 40, 88),
                               (uint8_t)clampi(p->patch == DRUM ? (last ? press / 2 : 0) : press * 3 / 4, 0, 100), (uint16_t)gap, (uint16_t)length};
    }
    h->size = (uint8_t)size;
    h->next = 0;
}

static void let_go(Alone *h, Player *p, int i)
{
    if (h->live[i]) key_change(p, (uint8_t)(GHOST + i), h->live[i], 0);
    h->live[i] = 0;
}

static void stop_alone(Alone *h, Player *p)
{
    let_go(h, p, 0);
    let_go(h, p, 1);
    h->size = 0;
    h->due = 0;
}

/* Every pass while nobody plays. STEPS counts the sixteenths of the pulse; STEP_MS is 0 without one. */
static void play_alone(Alone *h, Player *p, const Chord *c, uint32_t steps, float step_ms, uint32_t ms)
{
    for (int i = 0; i < 2; i++) {
        if (!h->live[i]) continue;
        if ((int32_t)(ms - h->ends[i]) >= 0) { let_go(h, p, i); continue; }
        int32_t part = (int32_t)((ms - h->began[i]) * 256u / (h->ends[i] - h->began[i]));          /* it swells and eases */
        int32_t swell = part < 128 ? part * 2 : part < 176 ? 256 : (256 - part) * 256 / 80;
        touch_key(p, (uint8_t)(GHOST + i), (uint8_t)(h->press[i] * swell >> 8));
    }
    if (!c->count) { h->due = 0; h->size = 0; return; }
    uint8_t stepped = step_ms > 1.0f, begins = steps != h->step;
    h->step = steps;
    if (!h->due || stepped != h->stepped) {             /* the clock came or went: begin another phrase */
        h->stepped = stepped;
        h->size = 0;
        h->due = ms + 1800u;
        return;
    }
    if (!h->size) {
        if ((int32_t)(ms - h->due) < 0 || (stepped && (!begins || steps % 4u))) return;          /* on a beat */
        compose(h, p, c, step_ms);
        h->due = stepped ? steps : ms;
    }
    if ((int32_t)((stepped ? steps : ms) - h->due) < 0) return;
    const Heard *now = &h->phrase[h->next];
    int i = h->next & 1;
    let_go(h, p, i);
    key_change(p, (uint8_t)(GHOST + i), now->note, now->velocity);
    h->live[i] = now->note;
    h->press[i] = now->press;
    h->began[i] = ms;
    h->ends[i] = ms + now->length;
    if (++h->next < h->size) {
        uint32_t gap = h->phrase[h->next].gap, span = stepped ? (uint32_t)((float)gap * step_ms) : gap;
        if (now->length < span * 7u / 8u && p->patch != DRUM) h->ends[i] = ms + span + 30u;                /* it sings, so it binds */
        h->due += gap;
        return;
    }
    h->size = 0;
    h->due = ms + now->length + (1500u + dice(&h->seed) % 3000u) * 80u / (uint32_t)(p->own[ALONE] + 10);
}
