/* SPDX-License-Identifier: GPL-3.0-only */
/* PELAGOS on the FM-1 platform: firmware/ (drivers, boot, USB, updater) and tools/ (build).
 *
 * The main loop owns one Player: it reads the panel, USB and the MIDI jack into it and
 * publishes a complete copy. The audio interrupt reads the last published copy. Panel
 * sensing and the MIDI jack parser follow OXIDE's (Joakim Eriksson, Charles Vestal). */
#include <stdint.h>
#define APP_EARLY_INIT din_init
#define APP_T5_POLL din_poll
#define FM1_INPUT_ANALOG(c, r, v, d) analog_read(c, r, v, d)
#define FM1_INPUT_DRIVE(c, r) analog_drive(c, r)
#define FM1_GLOW_NS 6000u
#define SETTINGS_AT 0x95000u
#define OTA_KEEP_ADDONS 1
static void analog_read(uint32_t c, uint32_t r, uint32_t v, uint32_t d);
static int analog_drive(uint32_t c, uint32_t r);
static void din_poll(void);
/* The updater's own check of where the app ends is conservative and always safe. */
static int ota_chip_key(uint32_t *key) { (void)key; return -1; }
#include "platform.c"
#include "fm1_uart.h"
#include "sense.c"
#include "sound.h"
#include "alone.h"
#include "take.h"
#include "scenes.h"

/* ---- what SAVE keeps. The sector at 0x95000 holds one record for each instrument, in the layout
 * that OXIDE and others share. Ours are three: how to wake up, and two with four setups each; and
 * three more once there is a take to keep. */
typedef struct { uint32_t key, len; uint8_t bytes[240]; } record_t;
static struct {
    uint32_t magic, len, crc, selection;
    int32_t octave;
    uint32_t spare[3];
    record_t first[8];
    uint32_t ext_magic, ext_crc;
    record_t extra[8];
} store;
_Static_assert(sizeof store <= 4096u, "settings must fit one sector");
#define FIRST_BYTES __builtin_offsetof(__typeof__(store), ext_magic)
enum { SETUPS = 8, NO_NOTE = 0xff };
enum { HAS_ECHO = 1, HAS_SUSTAIN = 2, HAS_PULSE = 4, HAS_BOOK = 8, HAS_WEATHER = 16, TALL_KIND = 32, LATE_READY = 64 };
/* The scale came later, into numbers that older versions read with a remainder: its key note is in
 * `section`, times 3, its ladder in `order`, times 3, and above the figure of the pulse are the kind
 * of chord, times 8, and the guide, times 64. Later still: kinds from the ninth on have a flag, and
 * the ready-made book is in `section`, times 36, with a flag from the eighth on. */
typedef struct {
    uint8_t version, patch, section, flags;            /* version 0: nothing saved here */
    int8_t octave, transpose;
    uint8_t bars, order, pages, knob[KNOBS], pulse[KNOBS], air[2], alone, chord[CHORD_MAX], book[BOOK_MAX][CHORD_MAX];
} Saved;
enum { MORE = 224 };                                   /* four setups; behind them four bytes for each */
_Static_assert(4u * sizeof(Saved) == MORE, "four setups must fit one record");
_Static_assert(sizeof(Packed) <= 720u, "a take must fit three records");
static uint32_t setups;                                /* a bit for each one in use */

static void read_store(void)
{
    if (st_read(SETTINGS_AT, &store, sizeof store)) memset(&store, 0, sizeof store);
    if (store.magic != 0x53425248u || store.len != FIRST_BYTES ||
        store.crc != ota_crc32(0, (const uint8_t *)&store + 12, FIRST_BYTES - 12u)) {
        memset(&store, 0, sizeof store);
        store.magic = 0x53425248u;
        store.len = FIRST_BYTES;
    }
    if (store.ext_magic != 0x58425248u || store.ext_crc != ota_crc32(0, (const uint8_t *)store.extra, sizeof store.extra))
        memset(store.extra, 0, sizeof store.extra);
}

static record_t *record(const char *name, int make)    /* 0 if there is none, or no room for it */
{
    uint32_t id = ota_crc32(0, (const uint8_t *)name, str_len(name));
    record_t *mine = 0;
    for (uint32_t i = 0; i < 16u; i++) {
        record_t *one = i < 8u ? &store.first[i] : &store.extra[i - 8u];
        if (one->key == id) { mine = one; break; }
        if (make && !mine && !one->key) mine = one;
    }
    if (!mine) return 0;
    if (mine->key != id || mine->len > sizeof mine->bytes) {
        memset(mine, 0, sizeof *mine);
        mine->key = id;
    }
    if (make) mine->len = sizeof mine->bytes;
    return mine;
}

/* Slot 0 is the wake-up, 1..8 are the setups. */
static Saved *slot(uint32_t which, int make)
{
    static const char *const NAME[3] = {"PELAGOS", "PELAGOS 1-4", "PELAGOS 5-8"};
    record_t *mine = record(NAME[(which + 3u) / 4u], make);
    return mine ? (Saved *)mine->bytes + (which ? (which - 1u) % 4u : 0u) : 0;
}

/* What the echo, the envelope and the vibrato are set to: four bits each, 0 for how they come. */
static uint8_t *more(uint32_t which)
{
    return (uint8_t *)slot(which - (which ? (which - 1u) % 4u : 0u), 0) + MORE + 4u * (which ? (which - 1u) % 4u : 0u);
}
static int32_t *small(Player *p, uint32_t i) { return i < 3u ? &p->fx[i] : i < 5u ? &p->env[i - 3u] : &p->lfo[i - 5u]; }
static uint32_t small_step(uint32_t i) { return i == TIME ? 1u : 10u; }

static Take take = {.knob = {100, 1}};
static Packed packed;
static const char *const TAKE_NAME[3] = {"PELAGOS TAKE 1", "PELAGOS TAKE 2", "PELAGOS TAKE 3"};

static int store_take(void)                            /* 1 if there was no room for it */
{
    take_pack(&take, &packed);
    for (uint32_t i = 0; i < 3u; i++) {
        record_t *part = record(TAKE_NAME[i], take.layers != 0);
        if (part) memcpy(part->bytes, (const uint8_t *)&packed + 240u * i, i < 2u ? 240u : sizeof packed - 480u);
        else if (take.layers) {
            part = record(TAKE_NAME[0], 0);
            if (part) part->bytes[0] = 0;
            return 1;
        }
    }
    return 0;
}

static void recall_take(void)
{
    for (uint32_t i = 0; i < 3u; i++) {
        const record_t *part = record(TAKE_NAME[i], 0);
        if (!part) return;
        memcpy((uint8_t *)&packed + 240u * i, part->bytes, i < 2u ? 240u : sizeof packed - 480u);
    }
    take_unpack(&take, &packed);
}

static int in_use(uint32_t which)
{
    const Saved *was = slot(which, 0);
    return was && was->version == 2u;
}

static int recall(Player *p, uint32_t which)
{
    const Saved *was = slot(which, 0);
    if (!was || was->version != 2u) return 0;
    p->patch = was->patch % PATCHES;
    p->section = was->section % SECTIONS;
    p->scale[TONIC] = was->section / SECTIONS % 12;
    p->turns[READY] = clampi(was->section / 36 + (was->flags & LATE_READY ? 7 : 0), 0, READIES);
    p->echo = (was->flags & HAS_ECHO) != 0;
    p->sustain = (was->flags & HAS_SUSTAIN) != 0;
    p->arp = (was->flags & HAS_PULSE) != 0;
    p->turning = (was->flags & HAS_BOOK) != 0;
    p->weather = (was->flags & HAS_WEATHER) != 0;
    p->turn_serial++;
    p->octave = clampi(was->octave, -2, 2);
    p->turns[BARS] = clampi(was->bars, 1, 8);
    p->turns[ORDER] = was->order % 3u;
    p->scale[MODE] = was->order / 3u % MODES;
    p->turns[TRANSPOSE] = clampi(was->transpose, -6, 6);
    p->pages = (uint8_t)clampi(was->pages, 0, BOOK_MAX);
    for (int k = 0; k < KNOBS; k++) p->knob[k] = clampi(was->knob[k], 0, 100);
    p->pulse[TEMPO] = clampi(was->pulse[TEMPO], SLOWEST, FASTEST);
    p->pulse[SHINE] = clampi(was->pulse[SHINE], 0, 100);
    p->pulse[LOUD] = clampi(was->pulse[LOUD], 0, 100);
    p->pulse[FIGURE] = was->pulse[FIGURE] % FIGURES;
    p->own[KIND] = clampi((was->pulse[FIGURE] >> 3 & 7) + (was->flags & TALL_KIND ? 8 : 0), 0, KINDS - 1);
    p->scale[GUIDE] = (was->pulse[FIGURE] >> 6) % 3u;
    p->air[AIR] = clampi(was->air[AIR], 0, 100);
    p->air[STORM] = clampi(was->air[STORM], 0, 100);
    p->own[ALONE] = clampi(was->alone, 0, 100);
    for (int c = -1; c < p->pages; c++) {
        const uint8_t *from = c < 0 ? was->chord : was->book[c];
        uint8_t *to = c < 0 ? p->chord : p->book[c].note, *count = c < 0 ? &p->count : &p->book[c].count;
        for (*count = 0; *count < CHORD_MAX && from[*count] < 128u; ++*count) to[*count] = from[*count];
    }
    const uint8_t *extra = more(which);
    for (uint32_t i = 0; i < 8u; i++) {
        int32_t usual = *small((Player *)&initial, i) / (int32_t)small_step(i), kept = (extra[i / 2u] >> i % 2u * 4u & 15) ^ usual;
        *small(p, i) = clampi(kept, 0, i == TIME ? TIMES - 1 : 10) * (int32_t)small_step(i);
    }
    release_pedal(p);
    return 1;
}

/* Erasing stops the audio interrupt for tens of milliseconds: the caller has faded the sound out. */
static int keep_setup(Player *p, uint32_t which)
{
    uint32_t took;
    const uint8_t *bytes = (const uint8_t *)&store;
    if (!flash_ok) return -1;
    read_store();                                      /* again: only the newest copy is written back */
    Saved *now = slot(which, 1);
    if (!now) return -1;
    *now = (Saved){.version = 2, .patch = p->patch, .octave = (int8_t)p->octave,
                   .section = (uint8_t)(p->section + SECTIONS * p->scale[TONIC] + 36 * (p->turns[READY] % 7)),
                   .flags = (uint8_t)((p->echo ? HAS_ECHO : 0) | (p->sustain ? HAS_SUSTAIN : 0) | (p->arp ? HAS_PULSE : 0)
                                      | (p->turning ? HAS_BOOK : 0) | (p->weather ? HAS_WEATHER : 0)
                                      | (p->own[KIND] >= 8 ? TALL_KIND : 0) | (p->turns[READY] >= 7 ? LATE_READY : 0)),
                   .transpose = (int8_t)p->turns[TRANSPOSE], .bars = (uint8_t)p->turns[BARS],
                   .order = (uint8_t)(p->turns[ORDER] + 3 * p->scale[MODE]), .pages = p->pages,
                   .air = {(uint8_t)p->air[AIR], (uint8_t)p->air[STORM]}, .alone = (uint8_t)p->own[ALONE]};
    for (int k = 0; k < KNOBS; k++) {
        now->knob[k] = (uint8_t)p->knob[k];
        now->pulse[k] = (uint8_t)p->pulse[k];
    }
    now->pulse[FIGURE] |= (uint8_t)((p->own[KIND] & 7) << 3 | p->scale[GUIDE] << 6);
    for (int i = 0; i < CHORD_MAX; i++) {
        now->chord[i] = i < p->count ? p->chord[i] : NO_NOTE;
        for (int c = 0; c < BOOK_MAX; c++) now->book[c][i] = c < p->pages && i < p->book[c].count ? p->book[c].note[i] : NO_NOTE;
    }
    uint8_t *extra = more(which);
    memset(extra, 0, 4);
    for (uint32_t i = 0; i < 8u; i++) {
        uint32_t step = small_step(i), usual = (uint32_t)*small((Player *)&initial, i) / step;
        extra[i / 2u] |= (uint8_t)(((uint32_t)*small(p, i) / step ^ usual) << i % 2u * 4u);
    }
    int left_out = !which && store_take();
    store.crc = ota_crc32(0, bytes + 12, FIRST_BYTES - 12u);
    store.ext_magic = 0x58425248u;
    store.ext_crc = ota_crc32(0, (const uint8_t *)store.extra, sizeof store.extra);
    if (fl_erase4k(SETTINGS_AT, &took) || fl_write(SETTINGS_AT + 12u, bytes + 12, sizeof store - 12u)
        || fl_write(SETTINGS_AT, bytes, 12u)) return -1;         /* the first words last: they make it valid */
    if (which) setups |= 1u << (which - 1u);
    return left_out;
}

static uint32_t kept_serial;                           /* the newest note when PLAY kept a chord */
static uint8_t knows;                                  /* somebody has saved something: no more tips */
static void wake(Player *p)
{
    if (!flash_ok) return;
    read_store();
    knows = (uint8_t)recall(p, 0);
    recall_take();
    for (uint32_t i = 0; i < SETUPS; i++) if (in_use(i + 1u)) setups |= 1u << i;
}

/* ---- sound */
static Synth synth __attribute__((section(".pool")));
static Space room __attribute__((section(".pool")));
static Player player, shared[2];
static Alone alone = {.seed = 1982};
static volatile uint32_t published, ready;
static volatile uint32_t loudness;                 /* 0..255, for the picture */
static volatile uint32_t slowest;                  /* the longest pass of the main loop: how late a key can be */
static volatile uint32_t busiest;                  /* the longest render so far, in 1/24 us; a block is 139,319 */

static volatile uint32_t hushed;                   /* fade to silence, for writing the flash */

static void app_audio(int32_t *out, uint32_t n)
{
    static int32_t open = 32768;
    if (!ready) return;
    uint32_t began = fm1_ticks();
    render(&synth, &room, &shared[published], out, n);
    began = fm1_ticks() - began;
    if (began > busiest) busiest = began;
    synth.busy = began > 105000u;                  /* three quarters of a block */
    synth.full = began > 76000u;                   /* more than half of one */
    int32_t peak = 0;
    for (uint32_t i = 0; i < 2u * n; i += 8u) {
        int32_t x = out[i] < 0 ? -out[i] : out[i];
        if (x > peak) peak = x;
    }
    uint32_t now = (uint32_t)peak >> 7, was = loudness;
    loudness = now > was ? was + (now - was + 7u) / 8u : was - (was - now + 15u) / 16u;
    if (!hushed && open == 32768) return;
    for (uint32_t i = 0; i < 2u * n; i += 2u) {
        open = clampi(open + (hushed ? -20 : 20), 0, 32768);           /* 37 ms from one to the other */
        out[i] = (int32_t)((int64_t)out[i] * open >> 15);
        out[i + 1u] = (int32_t)((int64_t)out[i + 1u] * open >> 15);
    }
}

/* The interrupt runs to completion, so it never sees a copy being written. */
static void publish(void)
{
    uint32_t next = published ^ 1u;
    memcpy(&shared[next], &player, sizeof player);
    RING_PUBLISH();
    published = next;
}

/* ---- the MIDI jack: DMA is latched in TIMER5, messages are parsed on the main loop */
static volatile uint8_t din_bytes[512] __attribute__((aligned(16)));
static void din_init(void)
{
    for (uint32_t i = 0; i < sizeof din_bytes; i++) din_bytes[i] = 0xff;
    fm1_uart1_midi_init(din_bytes, sizeof din_bytes);
}
static void din_poll(void) { fm1_uart1_rx_take(); }

/* ---- the clock: follow another machine, or lead it. Who leads is settled when the pulse starts. */
static uint32_t clock_at, led_at;
static uint8_t leading;
static void clock_in(uint8_t what)
{
    static uint32_t at[24], count;
    uint32_t now = fm1_ticks();
    if (leading) {                                   /* our own clock may come back to us */
        if (what != 0xfa || fm1_ms - led_at < 400u) return;
        leading = 0;
    }
    if (what == 0xfa || what == 0xfb) {              /* start, continue */
        if (what == 0xfa) player.ticks = ~0u, player.turn_serial++;
        player.halted = 0;
        if (count) player.follow = 1;
    } else if (what == 0xfc) {
        player.halted = player.follow;
    } else if (what == 0xf8) {
        if (count && fm1_ms - clock_at > 400u) count = 0;
        uint32_t span = count < 24u ? count : 24u;
        if (span >= 6u) {                            /* a beat's worth of ticks, in 1/24 us, to frames a step */
            player.sixteenth = (float)(now - at[(count - span) % 24u]) / (float)span * (6.0f * 44100.0f / 24000000.0f);
            player.pulse[TEMPO] = clampi((int)(44100.0f * 15.0f / player.sixteenth + .5f), SLOWEST, FASTEST);
            player.follow = 1;
        }
        at[count++ % 24u] = now;
        clock_at = fm1_ms;
        player.ticks++;
    }
}

static void clock_out(void)
{
    const volatile Pulse *u = &synth.pulse;
    static uint32_t sent;
    if (player.follow && fm1_ms - clock_at > 700u) player.follow = 0;            /* it has gone; keep its tempo */
    if (player.follow || !u->on) {
        if (leading) midi_send(0xfc, 0, 0);
        leading = 0;
        return;
    }
    uint32_t steps;
    float wait;
    do { steps = u->steps; wait = u->wait; } while (steps != u->steps);
    if (steps == ~0u) return;
    uint32_t due = steps * 6u + 1u + (uint32_t)clampi((int)((1.0f - wait / u->length) * 6.0f), 0, 5);
    if (!leading || due + 6u < sent) {
        midi_send(0xfa, 0, 0);
        leading = 1;
        led_at = fm1_ms;
        sent = due > 1u ? due - 1u : 0;
    }
    for (int i = 0; sent < due && i < 12; i++, sent++) midi_send(0xf8, 0, 0);
}

/* The same clock for the take: 32 units a sixteenth, -1 while it stands still. */
static int32_t clock_now(void)
{
    const volatile Pulse *u = &synth.pulse;
    uint32_t steps;
    float wait;
    do { steps = u->steps; wait = u->wait; } while (steps != u->steps);
    if (!u->on || steps == ~0u) return -1;
    return (int32_t)(steps * UNITS) + clampi((int)((1.0f - wait / u->length) * (float)UNITS), 0, UNITS - 1);
}

static void read_din(void)
{
    static uint32_t pos, size;
    static uint8_t status, msg[2];
    for (uint32_t i = 0; i < sizeof din_bytes; i++) {
        uint8_t b = din_bytes[pos];
        uint32_t next = (pos + 1u) % sizeof din_bytes;
        if (b == 0xff && din_bytes[next] == 0xff) break;
        din_bytes[pos] = 0xff;
        pos = next;
        if (b >= 0xf8) { clock_in(b); continue; }
        if (b & 0x80) {
            status = b < 0xf0 ? b : 0;
            size = 0;
        } else if (status) {
            msg[size++] = b;
            if (size == ((status & 0xe0) == 0xc0 ? 1u : 2u)) {
                player_midi(&player, status, msg[0], msg[1]);
                size = 0;
            }
        }
    }
}

/* ---- keys and lights */
static void analog_read(uint32_t c, uint32_t r, uint32_t v, uint32_t d)
{
    int id = FM1_KEYMAP[r][c];
    if (id >= 14) sense_sample((uint32_t)id - 14u, v, fm1_ticks(), (int)d);
}
static int analog_drive(uint32_t c, uint32_t r)
{
    int id = FM1_KEYMAP[r][c];
    return id >= 14 && sense_want_drive((uint32_t)id - 14u);
}

static const uint8_t SETUP_KEY[SETUPS] = {0, 2, 4, 6, 7, 9, 11, 12};     /* the first white keys */
static uint32_t saving, picked;                    /* SAVE is held; the key chosen with it, + 1 */
/* Hold a button and the lit keys belong to it: chords of the book, figures, layers, lightning. */
enum { ROLE_MS = 250 };
static int32_t role = -1;
static uint32_t asked;                             /* pressed while HOME was held: these only explained themselves */
static uint32_t holding(uint32_t button) { return (fm1_in.buttons & ~asked) >> button & 1u; }

static uint8_t held[27];
static uint32_t held_at[27];
static void panel_key(uint32_t k, uint32_t velocity)
{
    if ((saving || role >= 0) && velocity && !held[k]) {        /* these keys choose something, they make no sound */
        picked = k + 1u;
        return;
    }
    if (!!held[k] == !!velocity) return;
    if (velocity) held[k] = (uint8_t)fit(&player, 53 + 12 * player.octave + (int32_t)k), held_at[k] = fm1_ms;
    key_change(&player, (uint8_t)k, held[k], (uint8_t)velocity);
    midi_send(velocity ? 0x90 : 0x80, held[k], velocity);
    if (!velocity) held[k] = 0;
}

enum { OFF, ON, GLOW };
enum { TAP_MS = 600 };
static void light(uint32_t id, uint32_t state)
{
    fm1_led_key(id, state == ON);
    for (uint32_t col = 0; col < FM1_NCOL; col++)
        for (uint32_t row = 1; row < 5; row++)
            if (FM1_KEYMAP[row][col] == (int8_t)id) {
                if (state == GLOW) fm1_led_dim[col] |= (uint8_t)(1u << row);
                else fm1_led_dim[col] &= (uint8_t)~(1u << row);
            }
}

static Chord sounding(void)                        /* a copy: the interrupt may turn the page */
{
    const volatile Chord *now = &synth.now;
    Chord c;
    for (int i = 0; i < CHORD_MAX; i++) c.note[i] = now->note[i];
    c.count = now->count;
    return c;
}

static void keep_sounding(void)                    /* the book stops, its last chord stays */
{
    Chord last = sounding();
    for (int i = 0; i < CHORD_MAX; i++) player.chord[i] = last.note[i];
    player.count = last.count;
}

/* The keys that belong to a held button: 0 for none, or their light. */
static uint32_t role_light(uint32_t k)
{
    uint32_t n = 0;
    if (role == BTN_GLO) return GLOW;
    if (role == BTN_PLAY || role == BTN_SEL) {         /* the scale: bright, and its key note beats */
        int32_t note = 53 + 12 * player.octave + (int32_t)k;
        return !fits(&player, note) ? GLOW : note % 12 == player.scale[TONIC] && fm1_ms >> 8 & 1u ? GLOW : ON;
    }
    while (n < SETUPS && SETUP_KEY[n] != k) n++;
    if (n == SETUPS) return OFF;
    if (role == BTN_ARP) return (int32_t)n == player.pulse[FIGURE] ? ON : GLOW;
    if (role == BTN_REC) return n >= take.layers ? OFF : take.muted >> n & 1u ? GLOW : ON;
    if (role == BTN_SEQ) return n >= player.pages ? OFF : player.turning && *(const volatile uint8_t *)&synth.pulse.page % player.pages == n ? ON : GLOW;
    return OFF;
}

static int suggested(void);
static void show_lights(uint32_t keys, uint32_t help)
{
    static uint8_t shown[41];
    uint32_t want[41] = {0};
    uint32_t chooses = saving || role >= 0;
    want[BTN_OCT_DOWN] = player.octave < 0;
    want[BTN_OCT_UP] = player.octave > 0;
    want[BTN_FX] = player.echo;
    want[BTN_SEL] = player.section != BOTH;
    want[BTN_ENV] = player.sustain;
    want[BTN_LFO] = player.wheel ? ON : player.lfo[DEPTH] ? GLOW : OFF;
    want[BTN_HOME] = help;
    want[BTN_REC] = take.rec ? fm1_ms >> (take.rec == ARMED ? 8 : 7) & 1u : !take.layers ? OFF : take.resting ? GLOW : ON;
    want[BTN_EDIT] = fm1_in.buttons >> BTN_EDIT & 1u ? ON : holding(BTN_SEQ) ? (player.pages ? GLOW : OFF) : take.layers ? GLOW : OFF;
    want[BTN_PLAY] = player.count != 0;
    want[BTN_SAVE] = fm1_in.buttons >> BTN_SAVE & 1u;
    const volatile Pulse *u = &synth.pulse;
    want[BTN_ARP] = !player.arp ? OFF : u->on && u->step % 4u == 0u ? ON : GLOW;                 /* it beats */
    want[BTN_SEQ] = !player.pages ? OFF : player.turning && (!u->on || u->step < 8u) ? ON : GLOW;
    want[BTN_GLO] = player.weather;
    Chord c = sounding();
    for (int32_t k = 0; k < 27 && player.scale[GUIDE] && !chooses; k++)             /* the guide: the scale glows */
        if (fits(&player, 53 + 12 * player.octave + k)) want[KEY_LED((uint32_t)k)] = GLOW;
    for (int i = 0; i < c.count && !chooses && !player.scale[GUIDE]; i++) {
        int32_t k = c.note[i] - 53 - 12 * player.octave;
        if (k >= 0 && k < 27) want[KEY_LED((uint32_t)k)] = GLOW;
    }
    for (int i = 0; i < LIVE_COUNT && !chooses; i++) {                /* the keys that it plays by itself */
        int32_t k = player.key[i].note - 53 - 12 * player.octave;
        if (player.key[i].down && !by_hand(&player.key[i]) && k >= 0 && k < 27) want[KEY_LED((uint32_t)k)] = ON;
    }
    for (uint32_t k = 0; k < 27 && !saving; k++)
        if (role >= 0) want[KEY_LED(k)] = role_light(k);
        else if (keys >> k & 1u) want[KEY_LED(k)] = ON;
    int tip = suggested();                         /* the button to try next breathes */
    if (tip >= 0) want[tip] = fm1_ms >> 9 & 1u ? ON : GLOW;
    for (uint32_t i = 0; i < SETUPS && saving; i++) want[KEY_LED(SETUP_KEY[i])] = setups >> i & 1u ? ON : GLOW;
    for (uint32_t id = 0; id < 41; id++)
        if (shown[id] != want[id]) light(id, shown[id] = (uint8_t)want[id]);
}

/* ---- the words. One changed item is drawn per pass. */
static const char *const SOUNDS[PATCHES] = {"CITY BRASS", "SOLO HORN", "RAIN GLASS",
                                            "SILK STRINGS", "GHOST CHOIR", "NIGHT BRASS", "DUSTY PIANO", "TIMPANI",
                                            "DESERT REED", "ICE VOICE", "NEW WORLD", "DEEP BELLS"};
static const char *const BACKING[SECTIONS] = {"strings", "strings + choir", "choir"};
static const char *const KNOB[KNOBS] = {"SWELL", "TONE", "BACKING", "HALL"};
static const char *const FIGURE_NAME[FIGURES] = {"Pulse: rolling", "Pulse: heartbeat", "Pulse: climbing", "Pulse: gallop",
                                                   "Pulse: march", "Pulse: octaves", "Pulse: falling", "Pulse: drops"};
static const char *const TIME_NAME[TIMES] = {"1/16", "1/8", "3/16", "1/4", "3/8", "1/2"};
static const char *const ORDER_NAME[3] = {"Book: first to last", "Book: there and back", "Book: by chance"};

/* Nine buttons have knobs of their own while they are held. */
enum { PULSE_PAGE, BOOK_PAGE, AIR_PAGE, OWN_PAGE, TAKE_PAGE, SCALE_PAGE, ECHO_PAGE, SHAPE_PAGE, WAVE_PAGE, PAGES };
static const struct {
    uint8_t button, count;
    const char *name[KNOBS];
    int16_t low[KNOBS], high[KNOBS], by[KNOBS], shown[KNOBS];      /* shown: added to what the ring says */
} PAGE[PAGES] = {
    {BTN_ARP, 4, {"TEMPO", "COLOR", "LEVEL", "FIGURE"}, {SLOWEST, 0, 0, 0}, {FASTEST, 100, 100, FIGURES - 1}, {1, 2, 2, 1}, {0, 0, 0, 1}},
    {BTN_SEQ, 4, {"BARS", "ORDER", "SHIFT", "READY"}, {1, 0, -6, 0}, {8, 2, 6, READIES}, {1, 1, 1, 1}, {0, 1, 0, 0}},
    {BTN_GLO, 2, {"LEVEL", "STORM"}, {0, 0}, {100, 100}, {2, 2}, {0, 0}},
    {BTN_PLAY, 2, {"ALONE", "CHORD"}, {0, 0}, {100, KINDS - 1}, {5, 1}, {0, 1}},
    {BTN_REC, 2, {"LEVEL", "FOLLOW"}, {0, 0}, {100, 1}, {5, 1}, {0, 0}},
    {BTN_SEL, 3, {"KEY", "SCALE", "GUIDE"}, {0, 0, 0}, {11, MODES - 1, FITTED}, {1, 1, 1}, {0, 1, 0}},
    {BTN_FX, 3, {"ECHO", "TIME", "REPEATS"}, {0, 0, 0}, {100, TIMES - 1, 100}, {10, 1, 10}, {0, 0, 0}},
    {BTN_ENV, 2, {"ATTACK", "RELEASE"}, {0, 0}, {100, 100}, {10, 10}, {0, 0}},
    {BTN_LFO, 3, {"DEPTH", "SPEED", "DRIFT"}, {0, 0, 0}, {100, 100, 100}, {10, 10, 10}, {0, 0, 0}},
};
/* "Ready-made: 1 5 6 4": the steps of the scale that its chords stand on. */
static const char *ready_name(void)
{
    static char name[32] = "Ready-made:";
    char *to = name + 11;
    for (const char *step = READY_STEPS[player.turns[READY]]; *step; step++) *to++ = ' ', *to++ = *step;
    *to = 0;
    return name;
}

/* What the keys do meanwhile, or what the knobs are for. */
static const char *hint(int page)
{
    static const char *const HINT[PAGES] = {"Lit keys: another figure", "Lit keys: go to a chord", "Any key: lightning", "One key: a whole chord",
                                            "Lit keys: layers on and off", "", "The tape echo", "How notes begin and end", "Vibrato, and drift"};
    static char scale[40] = "Bright keys: ";
    if (page == SCALE_PAGE) {
        scale_name(&player, scale + 13, sizeof scale - 13);
        return scale;
    }
    if (page == BOOK_PAGE && !player.pages) return fm1_ms / 3000u & 1u ? "Or KNOB4: a ready-made book" : "Hold a chord, press SEQ";
    if (page == BOOK_PAGE && player.turns[READY] && fm1_ms / 3000u & 1u) return ready_name();
    if (page == TAKE_PAGE && !take.layers) return "Tap REC, play, tap again";
    return HINT[page];
}
static int32_t *page_values(int page)
{
    int32_t *const VALUES[PAGES] = {player.pulse, player.turns, player.air, player.own, take.knob, player.scale, player.fx, player.env, player.lfo};
    return VALUES[page];
}
static int page_held(void)
{
    for (int i = 0; i < PAGES; i++) if (holding(PAGE[i].button)) return i;
    return -1;
}
static const char *const KIND_NAME[KINDS] = {"Chords: triads", "Chords: sevenths", "Chords: ninths", "Chords: sus 2", "Chords: sus 4",
                                             "Chords: sixths", "Chords: add 9", "Chords: open fifths", "Chords: fourths",
                                             "Chords: thirteenths", "Chords: six nine", "Chords: octaves"};
static const char *const GUIDE_NAME[3] = {"OFF", "LIT", "FIT"};
static const char *notice;
static uint32_t notice_at;
static void say(const char *text) { notice = text; notice_at = fm1_ms; }

/* Until somebody has saved something: one thing at a time to try next. It goes once it is tried,
 * or after a while. */
enum { KEPT = 1, PLAYED = 2, PULSED = 4, WEATHERED = 8, RECORDED = 16, COLLECTED = 32, HELD = 64 };
static uint32_t tried, tip_at;
static int next_tip(const char **text)                 /* the button it is about, or -1 */
{
    static const struct { uint8_t what; int8_t button; const char *text; } TIP[] = {
        {KEPT, BTN_PLAY, "Hold a chord, press PLAY"}, {PLAYED, -1, "Now play a tune over it"}, {PULSED, BTN_ARP, "ARP: a pulse under it"},
        {WEATHERED, BTN_GLO, "GLO: rain, waves, thunder"}, {RECORDED, BTN_REC, "REC: keep what you play"},
        {COLLECTED, BTN_SEQ, "Hold a new chord, press SEQ"}, {HELD, BTN_FX, "Hold a button: it has more"}};
    static uint32_t about;
    *text = 0;
    if (knows) return -1;
    if (sounding().count) tried |= KEPT;
    for (uint32_t i = 0; i < sizeof TIP / sizeof TIP[0]; i++) {
        if (tried & TIP[i].what) continue;
        if (about != i) about = i, tip_at = fm1_ms;
        if (i && fm1_ms - tip_at > 60000u) { tried |= TIP[i].what; continue; }
        *text = TIP[i].text;
        return TIP[i].button;
    }
    return -1;
}
static int suggested(void)
{
    const char *text;
    int button = next_tip(&text);
    return text && fm1_ms - tip_at > 3000u && fm1_ms - notice_at > 1600u && role < 0 && !saving && !take.rec ? button : -1;
}

static void append(char *line, const char *text, uint32_t size)
{
    uint32_t n = str_len(line);
    str_cpy(line + n, text, size - n);
}

static uint32_t hash(uint32_t h, const char *s)
{
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

/* 1 if this item changed since it was last drawn; then the caller draws it and the pass ends. */
static int changed(uint32_t slot, uint32_t state, uint32_t *shown)
{
    if (shown[slot] == state) return 0;
    shown[slot] = state;
    return 1;
}

/* White, two greys, and one colour out of the picture. */
enum { BRIGHT = 0xf4f6fa, SOFT = 0x98a2b0, FAINT = 0x76818f, TRACK = 0x2a303a };
static const Col ACCENT[SCENES] = {0xff7048, 0x58d8cc, 0xff5cac, 0xff8c84, 0xa0b8ff, 0x64b4f0, 0x78dc98, 0xb494ff, 0xe88ca4,
                                   0x58e0b0, 0xff8a78, 0xb8a4ff, 0x6cc4e8, 0xff80b8, 0xff7a8c, 0x84c8dc};

static void help_line(uint32_t y, uint32_t tall, const char *name, int32_t x, const char *does, Col c)
{
    cv_begin(240, tall, C_BLACK);
    ink(14 * 16, 1, &LABEL, name, c, 14, 256, 0);
    ink(x * 16, -1, &TEXT, does, SOFT, 2, 256, 0);
    cv_blit(0, y);
    platform_poll();
}

/* Hold HOME and press a button, or turn a knob: it tells what it does. A tab parts the two columns. */
enum { NO_HELP, OVERVIEW, ASK, CARD };                 /* CARD + a button, or + 14 + a knob */
static const struct { const char *name, *line[6]; } CARDS[] = {
    [BTN_PLAY] = {"PLAY", {"TAP\tkeep the chord you hold", "\twith no keys: drop it", "+ KEY\ta chord out of the scale", "+ SEQ\tthat chord into the book", "+ KNOB1\thow often it plays alone", "+ KNOB2\tone of 12 kinds of chord"}},
    [BTN_REC] = {"REC", {"TAP\trecord what you play", "\ttap again: it repeats", "AGAIN\tadd a layer, up to 4", "+ KEY\tlayers on and off", "+ KNOB1\thow loud it is", "+ KNOB2\tfollow the chords"}},
    [BTN_EDIT] = {"EDIT", {"TAP\tthe take rests / plays", "HOLD\t2 s: erase the last layer", "\tof what REC recorded", "+ SEQ\ttake the last chord out", "\t2 s: empty the book"}},
    [BTN_SEQ] = {"SEQ", {"TAP\twith a chord: add it", "\twithout: the book plays", "+ KEY\tgo to a chord", "+ KNOBS\tbars, order, shift", "+ KNOB4\ta ready-made book", "+ EDIT\tlast chord out. 2 s: all"}},
    [BTN_ARP] = {"ARP", {"TAP\ta bass pulse, on / off", "+ KEY\tone of 8 figures", "+ KNOBS\ttempo, color, level"}},
    [BTN_GLO] = {"GLO", {"TAP\tthe weather, on / off", "+ KEY\tlightning, and a boom", "+ KNOB1\thow loud it is", "+ KNOB2\thow much thunder"}},
    [BTN_SEL] = {"SEL", {"TAP\tstrings, choir or both", "\tbehind your chord", "+ KEY\tthe scale starts there", "+ KNOB1\tits key note", "+ KNOB2\tone of 24 scales", "+ KNOB3\tlight it, or fit all keys"}},
    [BTN_FX] = {"FX", {"TAP\ttape echo, on / off", "+ KNOBS\tlevel, time, repeats"}},
    [BTN_ENV] = {"ENV", {"TAP\tsustain, on / off", "+ KNOB1\thow slowly notes begin", "+ KNOB2\thow long they ring"}},
    [BTN_LFO] = {"LFO", {"HOLD\tvibrato", "+ KNOB1\tvibrato that stays", "+ KNOB2\tits speed", "+ KNOB3\tdrift: old, unsteady"}},
    [BTN_SAVE] = {"SAVE", {"TAP\twake up like this", "+ KEY\tdim: save a setup there", "\tlit: load it", "\tlit, 2 s: replace it"}},
    [BTN_OCT_DOWN] = {"OCT-", {"TAP\tkeys an octave lower"}},
    [BTN_OCT_UP] = {"OCT+", {"TAP\tkeys an octave higher"}},
    [14 + ENC_PRESETS] = {"PRESETS", {"TURN\tthe sound: 12 of them", "\teach has its own picture"}},
    [14 + ENC_SELECT] = {"SELECT", {"TURN\tthe picture: 16 of them"}},
    [14 + ENC_ALGORITHM] = {"ALGORITHM", {"TURN\tslide the pitch", "\tit springs back"}},
    [14 + ENC_KNOB1] = {"KNOB1  SWELL", {"TURN\thow far the sound opens"}},
    [14 + ENC_KNOB1 + 1] = {"KNOB2  TONE", {"TURN\tdark or bright"}},
    [14 + ENC_KNOB1 + 2] = {"KNOB3  BACKING", {"TURN\tthe strings and the choir", "\tbehind your chord"}},
    [14 + ENC_KNOB1 + 3] = {"KNOB4  HALL", {"TURN\ta room, or a cathedral"}},
};

static void draw_help(uint32_t page, Col accent)
{
    static const char *const ROWS[12][2] = {
        {"PRESETS", "the sound"}, {"SELECT", "the picture"}, {"PLAY", "keep / drop a chord"}, {"REC", "record what you play"},
        {"EDIT", "rest / erase a take"}, {"SEQ", "the chord book"}, {"ARP", "a pulse"}, {"GLO", "the weather"},
        {"SEL", "the backing, the scale"}, {"FX  ENV", "echo, sustain"}, {"LFO", "hold for vibrato"}, {"ALGORITHM", "slide the pitch"},
    };
    if (page == OVERVIEW) {
        cv_begin(240, 24, C_BLACK);
        ink(14 * 16, 5, &TEXT, "Hold a button for its knobs and keys.", BRIGHT, 2, 256, 0);
        cv_blit(0, 0);
        for (uint32_t i = 0; i < 12u; i++) help_line(24 + 16 * i, 16, ROWS[i][0], 100, ROWS[i][1], accent);
        cv_begin(240, 24, C_BLACK);
        ink(14 * 16, 7, &LABEL, "HOME", BRIGHT, 14, 256, 0);
        ink(100 * 16, 5, &TEXT, "hold it to ask more", BRIGHT, 2, 256, 0);
        cv_blit(0, 216);
        return;
    }
    lcd_fill(0, 0, 240, 34, C_BLACK);
    cv_begin(240, 26, C_BLACK);
    ink(14 * 16, 2, &NAME, page == ASK ? "What does it do?" : CARDS[page - CARD].name, BRIGHT, 36, 256, 0);
    cv_blit(0, 34);
    for (uint32_t i = 0; i < 6u; i++) {
        const char *line = page == ASK ? (i == 0 ? "Press any button," : i == 1u ? "or turn a knob." : i == 2u ? "It will only tell you." : 0) : CARDS[page - CARD].line[i];
        char key[12] = "";
        uint32_t n = 0;
        if (line && page != ASK) {
            while (line[n] != '\t') key[n] = line[n], n++;
            key[n] = 0;
            line += n + 1u;
        }
        help_line(60 + 24 * i, 24, key, page == ASK ? 14 : 78, line ? line : "", accent);
    }
    cv_begin(240, 36, C_BLACK);
    ink(14 * 16, 18, &LABEL, "HOME", BRIGHT, 14, 256, 0);
    ink(78 * 16, 16, &TEXT, page == ASK ? "let go: back to playing" : "back to playing", SOFT, 3, 256, 0);
    cv_blit(0, 204);
}

/* The picture follows the sound. SELECT steps through all of them. */
static uint32_t picture = PYRAMIDS, chosen_at, sound_at, opening = 1, frames;

/* The film: nobody has touched anything for a while, so the words leave and the pictures cut
 * from shot to shot. Any key, knob, button or MIDI note ends it; that input still does its job. */
enum { IDLE_MS = 20000 };
static uint32_t touched_at, film, shot, shot_at, down_at;
static uint32_t turned_at[KNOBS], helped;
static const char *title = "PELAGOS";
static uint32_t evening;                           /* ms that the sunset has been seen with sound */
static void choose(uint32_t scene, const char *name)
{
    if (scene == SUNSET) evening = 0;
    picture = scene;
    title = name;
    chosen_at = fm1_ms;
}

/* Where the metronome is: one swing back and forth takes two beats. */
static uint16_t metronome(void)
{
    const volatile Pulse *u = &synth.pulse;
    if (!u->on) return 0;
    float part = 1.0f - u->wait / u->length;
    return (uint16_t)(((uint32_t)u->step * 512u + (uint32_t)clampi((int32_t)(part * 512.0f), 0, 512)) & 4095u);
}

static void look(View *v)
{
    uint32_t passed = fm1_ms - v->ms;
    if (picture == SUNSET && loudness > 6u && passed < 500u) evening += passed;
    v->dusk = (uint16_t)clampi((int32_t)(evening / 340u), 0, 1024);        /* six minutes from sun to moon */
    Chord c = sounding();
    const volatile Pulse *u = &synth.pulse;
    v->root = c.count ? c.note[0] % 12u : 12u;
    v->swing = metronome();
    v->beat = u->on ? u->steps / 8u : 0;
    /* Lightning: from the weather, and from GLO with a key. It flickers twice. */
    static uint32_t struck, struck_at, bolts;
    uint32_t strikes = *(const volatile uint8_t *)&synth.weather.flash + 256u * player.boom;
    if (strikes != struck) {
        v->strike = strikes >> 8 != struck >> 8 ? (uint8_t)(player.strike + 1u) : 0;
        struck = strikes;
        struck_at = fm1_ms;
        bolts++;
    }
    v->wet = player.weather ? (uint8_t)((60 + player.air[STORM] * 19 / 10) * (30 + player.air[AIR]) / 130) : 0;
    uint32_t age = fm1_ms - struck_at;
    v->bolt = (uint16_t)bolts;
    v->flash = (uint16_t)(!bolts || age > 520u ? 0 : age < 70u ? 256 : age < 130u ? 70 : age < 200u ? 220 : (520u - age) * 220u / 320u);
    v->ms = fm1_ms;
    v->tone = (uint8_t)clampi(player.knob[TONE], 1, 100);
    v->hall = (uint8_t)player.knob[HALL];
    v->level = loudness;
    v->since = fm1_ms - chosen_at;
    v->scene = (uint8_t)picture;
    v->zoom = 1;
    v->x = v->y = v->scan = 0;
    v->film = (uint8_t)film;
    v->sound = player.patch;
    v->title = title;
    v->serial = player.serial + player.boom;
    v->keys = v->chord = 0;
    uint32_t newest = 0;
    int32_t touch = 0;
    for (int i = 0; i < LIVE_COUNT; i++) {
        const Key *k = &player.key[i];
        int32_t key = k->note - 53 - 12 * player.octave;
        if (k->serial > newest) { newest = k->serial; v->note = k->note; }
        if (!k->active) continue;
        if (key >= 0 && key < 27) v->keys |= 1u << key;
        if (k->touch > touch) touch = k->touch;
    }
    for (int i = 0; i < c.count; i++) {
        int32_t key = c.note[i] - 53 - 12 * player.octave;
        if (key >= 0 && key < 27) v->chord |= 1u << key;
    }
    v->touch = (uint8_t)(v->touch + (touch - v->touch + (touch > v->touch ? 3 : -3)) / 4);     /* a glow, not a switch */
    static uint32_t chord_seen, turned, turned_ms;     /* the film cuts where the music turns */
    uint32_t chord = 0;
    for (int i = 0; i < c.count; i++) chord = chord * 131u + c.note[i];
    if (chord != chord_seen) { chord_seen = chord; turned = 1; turned_ms = fm1_ms; }
    if (fm1_ms - turned_ms > 300u) turned = 0;
    player.place = film ? FILM[shot % SHOTS].scene : (uint8_t)picture;
    if (!film) return;
    v->title = "";
    v->since = fm1_ms - shot_at;
    v->sound = (uint8_t)((player.patch + shot / SHOTS) % PATCHES);     /* another sky each time round */
    uint32_t length = FILM[shot % SHOTS].seconds * 1000u;
    int over = v->since >= length;
    if (over && u->on && u->step > 1u && v->since < length + 6000u) {  /* with a pulse, wait for the bar line */
        over = 0;
        v->since = length - 1u;
    }
    if (over || (turned && may_cut(shot, v->since))) {
        shot++;
        shot_at = fm1_ms;
        v->since = turned = 0;
        player.place = FILM[shot % SHOTS].scene;
    }
    film_shot(v, shot);
}

/* The take, along the foot of the picture: its notes by pitch and time, and where it is now. */
static void draw_take(Col accent)
{
    enum { LEFT = 14, WIDE = 212, FOOT = 142 };
    int32_t length = take.length, clock = take_clock(&take, clock_now(), fm1_ms), now = clock - take.origin, low = 127, high = 0;
    if (!take.layers) {
        if (take.rec != ROLLING) return;
        length = 4 * BAR;                              /* there is no end yet: the picture shrinks as it grows */
        while (length < now) length += length / 2;
    } else now = inside(now, length);
    for (int i = 0; i < take.count; i++) {
        if (take.note[i].note < low) low = take.note[i].note;
        if (take.note[i].note > high) high = take.note[i].note;
    }
    if (high - low < 12) high = low + 12;
    box(LEFT, FOOT, WIDE, 1, take.rec ? 0x702830 : TRACK);
    for (int i = 0; i < take.count; i++) {
        const TakeNote *n = &take.note[i];
        int32_t x = n->at * WIDE / length, w = n->length * WIDE / length, on = now >= n->at && now < n->at + n->length;
        if (x < 0) continue;
        if (!n->length) w = (now - n->at) * WIDE / length;
        if (w < 2) w = 2;
        if (x + w > WIDE) w = WIDE - x;
        int off = take.resting || take.muted >> (n->layer - 1) & 1;
        box(LEFT + x, FOOT - 3 - (n->note - low) * 12 / (high - low), w, 2, off ? 0x505a68 : on ? BRIGHT : accent);
    }
    if (clock >= 0 && now >= 0) box(LEFT + now * WIDE / length, FOOT - 17, 1, 18, take.rec ? 0xff5058 : take.resting ? 0x505a68 : 0xc8d0dc);
}

/* The scale, along the foot of the picture while SEL or PLAY is held: twelve semitones up from the
 * key note. The tones of the scale have their names, the others are a dot, and there is a line
 * under those of the chord that sounds. */
static void draw_ladder(Col accent)
{
    enum { LEFT = 13, EACH = 18, NAMES = 123 };
    Chord c = sounding();
    uint32_t tones = SCALES[player.scale[MODE]].tones, chord = 0;
    for (int i = 0; i < c.count; i++) chord |= 1u << (c.note[i] - player.scale[TONIC] + 120) % 12;
    for (int32_t y = top; y < top + STRIP; y++)
        for (int32_t x = 0; x < W; x++) blend(at(x, y), 0, 170);
    cv_oy = -top;
    for (int32_t i = 0; i < 12; i++) {
        int32_t x = LEFT + EACH * i;
        const char *name = note_name(&player, player.scale[TONIC] + i);
        if (tones >> i & 1u) ink((x + 8) * 16 - measure(&TEXT, name, 0) / 2, NAMES, &TEXT, name, i ? BRIGHT : accent, 0, 256, 0);
        else box(x + 7, NAMES + 7, 2, 2, FAINT);
        if (chord >> i & 1u) box(x + 1, NAMES + 17, 14, 2, accent);
    }
    cv_oy = 0;
}

static void draw(uint32_t help)
{
    static View view;
    static uint32_t shown[8], strip, strip_at, was_help = 99, wiped = STRIPS;
    enum { BANDS = 240 / STRIP };
    char text[40];
    uint32_t idle = fm1_ms - touched_at >= IDLE_MS;
    if (idle) help = 0;
    if (help != was_help || idle != film) {
        was_help = help;
        strip = 0;
        if (idle && !film) shot_at = fm1_ms;          /* go on with the shot after the last one seen */
        if (!idle && film) shot++;
        film = idle;
        wiped = 0;
        if (help) helped = 1, draw_help(help, ACCENT[picture]);
        else memset(shown, 0, sizeof shown);
        return;
    }
    if (help) return;
    /* Clear the screen a band at a time: all of it at once would hold up the keys for 0.1 s. */
    if (wiped < BANDS) {
        lcd_fill(0, STRIP * wiped++, 240, STRIP, C_BLACK);
        return;
    }
    if (notice && fm1_ms - notice_at > 1600u) notice = 0;
    if (film) goto moving;                           /* no words in the film */

    Col accent = ACCENT[picture];
    text[0] = 0;
    if (player.octave) {
        str_cpy(text, player.octave < 0 ? "OCT -" : "OCT +", sizeof text);
        fmt_int(text + str_len(text), player.octave < 0 ? -player.octave : player.octave);
    } else if (!helped) str_cpy(text, "HOME: HELP", sizeof text);
    if (sound_at && fm1_ms - sound_at < 2500u) {       /* which of them this is */
        fmt_int(text, player.patch + 1);
        append(text, " / 12", sizeof text);
    }
    if (changed(0, hash(hash(2166136261u, text), SOUNDS[player.patch]), shown)) {
        cv_begin(240, 22, C_BLACK);
        ink(14 * 16, 0, &NAME, SOUNDS[player.patch], BRIGHT, 36, 256, 0);
        ink(226 * 16 - measure(&LABEL, text, 14), 5, &LABEL, text, FAINT, 14, 256, 0);
        cv_blit(0, 144);
        return;
    }

    text[0] = 0;                                     /* the chord that sounds, or what just happened */
    Chord c = sounding();
    int page = page_held();
    char where[8] = "0 of 0";
    const char *rest = notice, *tip = 0;
    if (!notice && page >= 0 && fm1_ms - down_at >= ROLE_MS) rest = hint(page);
    if (!rest && take.rec) rest = take.rec == ARMED ? "Play. It records from there." : take.layers ? "A new layer. REC ends it." : "Recording. REC ends it.";
    if (!rest && c.count && fm1_ms / 4000u & 1u) {
        next_tip(&tip);
        if (fm1_ms - tip_at > 3000u) rest = tip;
    }
    uint32_t told = rest != 0;
    if (!told) chord_name(&player, &c, text, sizeof text);
    if (!told) rest = c.count ? BACKING[player.section] : "Hold a chord, press PLAY";
    if (!told && player.turning && player.pages) {
        where[0] = (char)('1' + *(const volatile uint8_t *)&synth.pulse.page % player.pages);
        where[5] = (char)('0' + player.pages);
        rest = where;
    }
    if (changed(1, hash(hash(2166136261u ^ accent, text), rest), shown)) {
        cv_begin(240, 20, C_BLACK);
        int32_t x = ink(14 * 16, 0, &TEXT, text, accent, 6, 256, 0);
        ink(x + (*text ? 144 : 0), 0, &TEXT, rest, told ? BRIGHT : SOFT, 3, 256, 0);
        cv_blit(0, 166);
        return;
    }

    for (uint32_t k = 0; k < KNOBS; k++) {           /* the knob in your hand lights up */
        uint32_t hot = turned_at[k] && fm1_ms - turned_at[k] < 1200u, blank = page >= 0 && k >= PAGE[page].count;
        int32_t value = page < 0 ? player.knob[k] : page_values(page)[k], full = value;
        const char *name = page < 0 ? KNOB[k] : blank ? "" : PAGE[page].name[k];
        if (page >= 0 && !blank) {
            full = (value - PAGE[page].low[k]) * 100 / (PAGE[page].high[k] - PAGE[page].low[k]);
            value += PAGE[page].shown[k];
        }
        if (!changed(2u + k, hash(((uint32_t)(value + 100) << 1 | hot) * 2654435761u ^ accent, name), shown)) continue;
        if (blank) {
            lcd_fill(60 * k, 188, 60, 52, C_BLACK);
            return;
        }
        cv_begin(60, 52, C_BLACK);
        ring(30, 18, 14, full, accent, TRACK, BRIGHT);
        fmt_int(text, value);
        if (page == ECHO_PAGE && k == TIME) str_cpy(text, TIME_NAME[value], sizeof text);
        if (page == TAKE_PAGE && k == TAKE_FOLLOWS) str_cpy(text, value ? "ON" : "OFF", sizeof text);
        if (page == SCALE_PAGE && k == GUIDE) str_cpy(text, GUIDE_NAME[value], sizeof text);
        if (page == BOOK_PAGE && k == READY && !value) str_cpy(text, "OFF", sizeof text);
        if (page == SCALE_PAGE && k == TONIC) {        /* "Bb" needs the small letters */
            str_cpy(text, note_name(&player, value), sizeof text);
            ink(30 * 16 - measure(&TEXT, text, 0) / 2, 9, &TEXT, text, hot ? BRIGHT : SOFT, 0, 256, 0);
        } else ink(30 * 16 - measure(&LABEL, text, 0) / 2, 11, &LABEL, text, hot ? BRIGHT : SOFT, 0, 256, 0);
        ink(30 * 16 - measure(&LABEL, name, 8) / 2, 36, &LABEL, name, hot || page >= 0 ? BRIGHT : FAINT, 8, 256, 0);
        cv_blit(60 * k, 188);
        return;
    }
moving:
    if (fm1_ms - strip_at >= 8u) {                   /* the last strip has left the canvas */
        if (!strip) look(&view);
        scene_strip(strip, &view);
        if (!film && strip == STRIPS - 1u && (role == BTN_SEL || role == BTN_PLAY)) draw_ladder(ACCENT[picture]);
        else if (!film && strip == STRIPS - 1u && (take.layers || take.rec)) draw_take(ACCENT[picture]);
        cv_blit(0, (film ? 48u : 0u) + strip * STRIP);
        strip_at = fm1_ms;
        strip = (strip + 1u) % STRIPS;
        if (!strip) frames++;
    }
}

/* The chord that one finger found, by its name. */
static int32_t found;
static Chord found_chord;
static void tell_chord(void)
{
    static char name[40];
    memcpy(found_chord.note, player.chord, CHORD_MAX);
    found_chord.count = player.count;
    chord_name(&player, &found_chord, name, sizeof name);
    say(name);
}

static void tell_scale(void)
{
    static char name[40];
    scale_name(&player, name, sizeof name);
    say(name);
}

/* The clicks of a knob, unless HOME is held: then they were a question. */
static uint32_t home_at;
static int32_t turned(uint32_t knob)
{
    int32_t clicks = fm1_enc_take(knob);
    return home_at ? 0 : clicks;
}

/* ---- the main loop */
static void app_main(void)
{
    static const uint8_t WORKING[] = {BTN_OCT_DOWN, BTN_OCT_UP, BTN_FX, BTN_SEL, BTN_ENV, BTN_LFO,
                                      BTN_EDIT, BTN_HOME, BTN_PLAY, BTN_REC, BTN_ARP, BTN_SAVE, BTN_SEQ, BTN_GLO};
    uint32_t sensed = 0, previous = 0, help = 0, ribbon_at = 0, sound = SUN, notes_seen = 0, tuned = 0, save_at = 0,
             save_to = 0, fresh = 0, pick_at = 0, rec_ms = 0, unbook = 0;
    int32_t rec_clock = 0;
    palette_set(4u);                                 /* the updater's and recovery's pages: plain grey */
    /* A faint light marks the buttons that do something. The two lower key rows feel pressure. */
    for (uint32_t c = 0; c < FM1_NCOL; c++)
        for (uint32_t r = 1; r <= 4; r++) {
            int id = FM1_KEYMAP[r][c];
            for (uint32_t i = 0; i < sizeof WORKING; i++)
                if (id == WORKING[i]) fm1_led_bg[c] |= (uint8_t)(1u << r);
            if (r >= 3 && id >= 14) sensed |= 1u << (id - 14);
        }
    fm1_led_bg_ns = 2000u;
    sn_cfg.drive = 2;
    sense_init(sensed);
    sense_cal_reset();
    fm1_an.drive = sn_cfg.drive;
    fm1_an.con = FM1_ADC_CON(7, 2);
    player = initial;
    wake(&player);
    sound = player.patch;                            /* the opening picture stays until the first note */
    synth_init(&synth);
    publish();
    RING_PUBLISH();
    ready = 1;
    chosen_at = touched_at = fm1_ms;
    uint32_t pass = fm1_ticks();
    for (;;) {
        uint8_t st, a, b;
        uint32_t keys, edges, pressed, released;
        int32_t step;
        sense_ev_t ev;
        step = (int32_t)(fm1_ticks() - pass);
        pass += (uint32_t)step;
        if (fm1_ms > 1500u && (uint32_t)step > slowest) slowest = (uint32_t)step;
        platform_poll();
        while (midi_get(&st, &a, &b))
            if (st >= 0xf8) clock_in(st);
            else player_midi(&player, st, a, b);
        read_din();
        clock_out();

        keys = fm1_in.notes;
        uint32_t touched = keys || fm1_in.buttons || player.serial != notes_seen;
        notes_seen = player.serial;
        edges = (keys ^ previous) & ~sensed & 0x7ffffffu;
        previous = keys;
        for (uint32_t k = 0; k < 27; k++)
            if (edges >> k & 1u) panel_key(k, keys >> k & 1u ? 90u : 0u);
        while (sense_take(&ev)) {
            if (ev.key >= 27 || !(sensed >> ev.key & 1u)) continue;
            if (ev.type == EV_ON) panel_key(ev.key, ev.vel ? ev.vel : 1u);
            if (ev.type == EV_OFF) panel_key(ev.key, 0);
        }
        for (uint32_t k = 0; k < 27; k++)
            if (held[k] && (sensed >> k & 1u)) touch_key(&player, (uint8_t)k, sense_pressure(k));
            else if (held[k] && player.patch != DUST && player.patch != DRUM && player.patch != BELL)
                touch_key(&player, (uint8_t)k, (uint8_t)clampi((int32_t)(fm1_ms - held_at[k] - 350u) / 24, 0, 62));  /* these open by themselves */

        pressed = fm1_input_edges(&released);
        /* HOME: a tap shows the overview. Held, it asks: the next button or knob only explains itself. */
        if (pressed >> BTN_HOME & 1u) home_at = fm1_ms | 1u;
        if (home_at && fm1_in.buttons >> BTN_HOME & 1u) {
            uint32_t others = pressed & 0x3fffu & ~(1u << BTN_HOME);
            for (uint32_t i = 0; i < 14u; i++) if (others >> i & 1u) help = CARD + i, asked |= 1u << i;
            for (uint32_t i = 0; i < 7u; i++) if (fm1_enc_take(i)) help = CARD + 14u + i, touched = 1;
            if (help < CARD && fm1_ms - home_at > 400u) help = ASK;
        }
        if (released >> BTN_HOME & 1u && home_at) {
            if (help == ASK) help = NO_HELP;
            else if (fm1_ms - home_at <= 400u) help = help ? NO_HELP : OVERVIEW;
            home_at = 0;
        }
        pressed &= ~asked;
        released &= ~asked;
        asked &= fm1_in.buttons;
        if (pressed >> BTN_OCT_DOWN & 1u && player.octave > -2) player.octave--;
        if (pressed >> BTN_OCT_UP & 1u && player.octave < 2) player.octave++;
        if (pressed & (1u << BTN_SEL | 1u << BTN_ARP | 1u << BTN_GLO | 1u << BTN_SEQ | 1u << BTN_PLAY | 1u << BTN_REC | 1u << BTN_EDIT | 1u << BTN_FX | 1u << BTN_ENV | 1u << BTN_LFO))
            tuned = fresh = 0, down_at = fm1_ms;
        uint32_t tap = released && !fresh && !tuned && fm1_ms - down_at < TAP_MS;        /* longer: only a look at its knobs */
        uint32_t fingers = 0;
        for (int i = 0; i < LIVE_COUNT; i++) fingers |= player.key[i].down && by_hand(&player.key[i]);
        /* A button that is held owns the keys that are lit. */
        role = -1;
        for (uint32_t i = 0; i < PAGES; i++)
            if (i != ECHO_PAGE && i != SHAPE_PAGE && i != WAVE_PAGE && holding(PAGE[i].button) && fm1_ms - down_at >= ROLE_MS) role = PAGE[i].button;
        if (page_held() >= 0 && fm1_ms - down_at > TAP_MS) tried |= HELD;
        if (role >= 0 && picked) {
            uint32_t key = picked - 1u, n = 0;
            while (n < SETUPS && SETUP_KEY[n] != key) n++;
            tuned = 1;
            if (role == BTN_GLO) player.strike = (uint8_t)key, player.boom++;
            if (role == BTN_PLAY) {
                find_chord(&player, found = 53 + (int32_t)key);
                player.turning = 0;
                tell_chord();
            }
            if (role == BTN_SEL) {
                player.scale[TONIC] = (53 + (int32_t)key) % 12;
                tell_scale();
            }
            if (role == BTN_ARP && n < FIGURES) player.pulse[FIGURE] = (int32_t)n, say(FIGURE_NAME[n]);
            if (role == BTN_SEQ && n < player.pages) {
                if (player.turning && !fresh) player.jump_to = (uint8_t)n, player.jump++;
                else {                               /* the book rested: its chords by hand, one key each */
                    player.turning = 0;
                    fresh = 1;
                    for (int i = 0; i < CHORD_MAX; i++) player.chord[i] = (uint8_t)clampi(player.book[n].note[i] + player.turns[TRANSPOSE], 0, 127);
                    player.count = player.book[n].count;
                }
            }
            if (role == BTN_REC && n < take.layers) {
                static char layer[] = "Layer 0 is off";
                take.muted ^= (uint8_t)(1u << n);
                layer[6] = (char)('1' + n);
                str_cpy(layer + 11, take.muted >> n & 1u ? "off" : "on", 4);
                say(layer);
            }
            picked = 0;
        }
        if (released >> BTN_SEL & 1u && tap) {         /* held, it has the scale */
            static const char *const NOW[SECTIONS] = {"Backing: strings", "Backing: strings + choir",
                                                      "Backing: choir"};
            player.section = (uint8_t)((player.section + 1u) % SECTIONS);
            say(NOW[player.section]);
        }
        if (released >> BTN_FX & 1u && tap) {
            player.echo ^= 1u;
            say(player.echo ? "Echo on" : "Echo off");
        }
        if (released >> BTN_ENV & 1u && tap) {
            player.sustain ^= 1u;
            release_pedal(&player);
            say(player.sustain ? "Sustain on" : "Sustain off");
        }
        /* REC counts from the moment it goes down, but acts when it comes up: held, it has knobs. */
        if (pressed >> BTN_REC & 1u) rec_clock = clock_now(), rec_ms = fm1_ms;
        if (released >> BTN_REC & 1u && tap) {
            static char more_of_it[] = "Layer 0 plays too";
            uint32_t was = take.rec, room = (uint32_t)take_rec(&take, &player, rec_clock, rec_ms);
            tried |= RECORDED;
            more_of_it[6] = (char)('0' + take.layers);
            if (was == ARMED) say("Nothing recorded");
            else if (was == ROLLING) say(take.layers > 1u ? more_of_it : "It repeats. REC: a layer.");
            else if (!room) say(take.layers >= TAKE_LAYERS ? "4 layers: that is all" : "The take is full");
            else notice = 0;
        }
        if (take.full && !take.rec) take.full = 0, say("The take is full. It repeats.");
        /* EDIT erases. With SEQ held a tap takes the last chord out of the book, two seconds empty it. */
        if (pressed >> BTN_EDIT & 1u) unbook = holding(BTN_SEQ);
        if (unbook && holding(BTN_EDIT) && !tuned && player.pages) {
            if (fm1_ms - down_at > 700u) say("Keep holding: empty the book");
            if (fm1_ms - down_at > 2200u) {
                player.turns[READY] = 0;
                player.pages = player.turning = player.count = 0;
                tuned = 1;
                say("The book is empty");
            }
        }
        if (unbook && released >> BTN_EDIT & 1u) {
            static char out[] = "Chord 0 is out";
            if (tap && player.pages) {
                if (player.pages == 1u) keep_sounding(), player.turning = 0;
                player.turns[READY] = 0;             /* changed by hand: it follows the scale no more */
                out[6] = (char)('0' + player.pages--);
                say(out);
            } else if (tap) say("The book is empty");
            tuned = 1;                               /* and SEQ, when it comes up, was no tap */
            unbook = tap = 0;
        }
        /* Alone it is for what REC made: a tap rests it, two seconds erase its newest layer. */
        if (released >> BTN_EDIT & 1u && tap) {
            if (take.rec) take_erase(&take, &player), say("Thrown away. REC: again.");
            else if (!take.layers) say("Record something with REC");
            else take.resting ^= 1u, say(take.resting ? "The take rests" : "The take plays");
        }
        if (holding(BTN_EDIT) && !unbook && !tuned && take.layers && !take.rec) {
            static char keep[] = "Keep holding: erase layer 0", gone[] = "Layer 0 is gone";
            keep[26] = gone[6] = (char)('0' + take.layers);
            if (fm1_ms - down_at > 700u) say(take.layers > 1u ? keep : "Keep holding: erase the take");
            if (fm1_ms - down_at > 2200u) {
                say(take.layers > 1u ? gone : "The take is gone");
                take_erase(&take, &player);
                tuned = 1;
            }
        }
        /* PLAY takes the chord under the fingers at once. Without one it lets the chord go, when the
         * button comes up, so that it can be held to reach its knob. */
        if ((pressed >> BTN_PLAY & 1u && fingers) || (released >> BTN_PLAY & 1u && tap)) {
            uint32_t had = sounding().count, book = player.turning;
            fresh = 1;
            catch_chord(&player);
            forget_chord(&alone);
            player.turning = 0;
            kept_serial = player.serial;
            say(player.count ? book ? "Chord kept. The book rests." : "Chord kept. Play over it."
                : had ? "Chord dropped" : "Hold a chord first");
        }
        /* ARP, GLO and SEQ start at once. A second tap stops them; holding the button only
         * shows its knobs. */
        if (pressed >> BTN_ARP & 1u && (!player.arp || player.halted)) {
            fresh = player.arp = 1;
            player.halted = 0;
            tried |= PULSED;
            say(sounding().count ? "Pulse on" : "Pulse on. Keep a chord first.");
        }
        if (released >> BTN_ARP & 1u && tap) {
            player.arp = 0;
            say("Pulse off");
        }
        if (pressed >> BTN_GLO & 1u && !player.weather) {
            fresh = player.weather = 1;
            tried |= WEATHERED;
            say("Weather on");
        }
        if (released >> BTN_GLO & 1u && tap) {
            player.weather = 0;
            say("Weather off");
        }
        if (pressed >> BTN_SEQ & 1u) {
            static char added[] = "Chord 0 is in the book";
            int one = holding(BTN_PLAY) && player.count && !player.turning;     /* PLAY is held: the chord of one finger */
            fresh = 1;
            if (fingers || one) {
                if (player.pages < BOOK_MAX) player.turns[READY] = 0;
                int page = fingers ? write_page(&player) : add_page(&player);
                forget_chord(&alone);
                added[6] = (char)('0' + page);
                say(page ? added : "The book is full: 8 chords");
                tuned = 1;
                tried |= COLLECTED;
            } else if (!player.pages) say("Hold a chord, press SEQ");
            else if (!player.turning || player.halted) {
                player.turning = 1;
                player.turn_serial++;
                player.halted = 0;
                say("The book plays");
            } else fresh = 0;
        }
        if (released >> BTN_SEQ & 1u && tap && !unbook) {
            keep_sounding();
            player.turning = 0;
            say("The book rests");
        }

        /* SAVE alone: wake up like this. With a white key: a dim one saves there, a lit one loads,
         * and a lit one held for two seconds is replaced. */
        if (pressed >> BTN_SAVE & 1u) saving = 1, picked = 0, tuned = 0, down_at = fm1_ms;
        if (saving) {
            static char text[] = "Keep holding: replace 0", done[] = "Setup 0 loaded";
            uint32_t setup = 0;
            for (uint32_t i = 0; i < SETUPS; i++) if (picked == SETUP_KEY[i] + 1u) setup = i + 1u;
            uint32_t down = picked && keys >> (picked - 1u) & 1u;
            if (setup) text[22] = done[6] = (char)('0' + setup);
            if (picked && !pick_at) pick_at = fm1_ms, tuned = 1;
            if (picked && !setup) { say("Use the first 8 white keys"); picked = pick_at = 0; }
            else if (picked && !(setups >> (setup - 1u) & 1u)) { save_to = setup; save_at = fm1_ms | 1u; picked = pick_at = 0; }
            else if (picked && down && fm1_ms - pick_at > 2200u) { save_to = setup; save_at = fm1_ms | 1u; picked = pick_at = 0; }
            else if (picked && down && fm1_ms - pick_at > 600u) say(text);
            else if (picked && !down) {
                if (fm1_ms - pick_at < 1200u && recall(&player, setup)) say(done);
                picked = pick_at = 0;
            } else if (!tuned && fm1_ms - down_at >= TAP_MS) say("Keys 1-8: lit loads, dim saves");
            if (!(fm1_in.buttons >> BTN_SAVE & 1u)) {
                if (!tuned && !save_at && fm1_ms - down_at < TAP_MS) save_to = 0, save_at = fm1_ms | 1u;
                saving = picked = pick_at = 0;
            }
        }
        if (save_at) {                               /* fade out, write in silence, come back */
            static char kept[] = "Saved on key 0";
            hushed = 1;
            if (fm1_ms - save_at > 60u) {
                if (take.rec) take_close(&take, &player, take_clock(&take, clock_now(), fm1_ms));
                kept[13] = (char)('0' + save_to);
                int bad = keep_setup(&player, save_to);
                say(bad < 0 ? "Could not save" : bad ? "Saved, without the take" : save_to ? kept : "Saved. It wakes up like this.");
                if (bad >= 0) knows = 1;
                hushed = save_at = 0;
                pass = fm1_ticks();
            }
        }
        if (pressed >> BTN_LFO & 1u) player.wheel = 100;
        if (released >> BTN_LFO & 1u) player.wheel = 0;
        if (film && help) help = NO_HELP;            /* the film closed the help page */

        step = turned(ENC_PRESETS);
        if (step) touched = 1, sound_at = fm1_ms;
        if (step) player.patch = (uint8_t)(((player.patch + step) % PATCHES + PATCHES) % PATCHES);
        if (player.patch != sound || (opening && player.serial)) {
            sound = player.patch;                    /* also from a MIDI program change */
            opening = 0;
            choose(sound, SOUNDS[sound]);            /* the pictures are in the order of the sounds */
        }
        step = turned(ENC_SELECT);
        if (step) {
            touched = 1;
            opening = 0;
            choose((uint32_t)((((int32_t)picture + step) % SCENES + SCENES) % SCENES), "");
        }
        step = turned(ENC_ALGORITHM);          /* the ribbon: it springs back by itself */
        if (step) {
            player.ribbon = clampi(player.ribbon + step, -12, 12);
            ribbon_at = fm1_ms;
            touched = 1;
        } else if (player.ribbon && fm1_ms - ribbon_at > 450u) player.ribbon = 0;
        for (uint32_t k = 0; k < KNOBS; k++) {
            step = turned(ENC_KNOB1 + k);
            if (!step) continue;
            turned_at[k] = fm1_ms;
            touched = 1;
            int page = page_held();
            if (page < 0) {
                player.knob[k] = clampi(player.knob[k] + 2 * step, 0, 100);
                continue;
            }
            tuned = 1;
            if (k >= PAGE[page].count) continue;
            int32_t *p = &page_values(page)[k];
            if (page == BOOK_PAGE && k == READY) {     /* a book that is made already: never over your own */
                if (player.pages && !*p) {
                    say("Empty yours first: hold EDIT");
                    continue;
                }
                *p = clampi(*p + step, 0, READIES);
                tried |= COLLECTED;
                if (*p && !player.turning) player.turning = 1, player.turn_serial++, player.halted = 0;       /* to hear it */
                if (!*p) keep_sounding(), player.pages = player.turning = 0;
                say(*p ? ready_name() : "The book is empty");
                continue;
            }
            if (page == SCALE_PAGE && k == TONIC) *p = ((*p + step) % 12 + 12) % 12;       /* round and round */
            else *p = clampi(*p + PAGE[page].by[k] * step, PAGE[page].low[k], PAGE[page].high[k]);
            if (page == PULSE_PAGE && k == TEMPO && player.follow) say("The MIDI clock sets the tempo");
            if (page == PULSE_PAGE && k == FIGURE) say(FIGURE_NAME[*p]);
            if (page == BOOK_PAGE && k == ORDER) say(ORDER_NAME[*p]);
            if (page == TAKE_PAGE && k == TAKE_FOLLOWS) say(*p ? "It moves with the chords" : "It stays as you played it");
            if (page == OWN_PAGE && k == ALONE) say(*p ? "Left alone, it plays on" : "It never plays by itself");
            if (page == OWN_PAGE && k == KIND) {
                Chord was = found_chord;
                say(KIND_NAME[*p]);
                if (found && !player.turning && player.count == was.count && !memcmp(player.chord, was.note, CHORD_MAX)) {
                    find_chord(&player, found);      /* the chord of one finger changes with it, to hear what it is */
                    tell_chord();
                }
            }
            if (page == SCALE_PAGE && k != GUIDE) tell_scale();
            if (page == SCALE_PAGE && k == GUIDE)
                say(*p == FITTED ? "Every key fits the scale" : *p ? "The keys of the scale glow" : "The guide is off");
        }
        if (touched) touched_at = fm1_ms;
        static uint32_t made;                        /* a ready-made book is built again when the scale or the kind of chord changes */
        uint32_t from = (uint32_t)(player.turns[READY] << 13 | player.scale[TONIC] << 9 | player.scale[MODE] << 4 | player.own[KIND]);
        if (!player.turns[READY]) made = 0;
        else if (from != made) made = from, ready_book(&player);
        remember(&alone, &player, fm1_ms);
        uint32_t before = player.serial;
        Chord under = sounding();
        for (int i = 0; i < LIVE_COUNT; i++) if (player.count && player.key[i].down && by_hand(&player.key[i])) tried |= player.key[i].serial > kept_serial ? PLAYED : 0u;
        take_pass(&take, &player, &under, clock_now(), fm1_ms);
        if (notes_seen == before) notes_seen = player.serial;    /* nor do those of the take: nobody touched anything */
        if (touched || !film || !player.own[ALONE] || player.halted || (take.layers && !take.resting)) stop_alone(&alone, &player);
        else {
            const volatile Pulse *u = &synth.pulse;
            Chord c = sounding();
            play_alone(&alone, &player, &c, u->steps, u->on ? u->length * (1.0f / 44.1f) : 0.0f, fm1_ms);
            notes_seen = player.serial;              /* its own notes do not count as somebody playing */
        }
        publish();
        show_lights(keys, help);
        draw(help);
    }
}
