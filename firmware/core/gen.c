/* OPENMPK3 — generative tools. */
#include "gen.h"
#include "arp.h"

static uint32_t r;
static uint32_t rnd(void) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r; }
static int rr(int n) { return n > 0 ? (int)(rnd() % (uint32_t)n) : 0; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

#define STEP 24                                     /* one 1/16 in 96 PPQN units */
#define BAR  LOOP_BAR

static bool room(const looper_t *l, int n) { return l->n + n <= LOOP_MAX_EVENTS - 8; }
static bool cut;                                    /* part of the idea didn't fit in the event memory */

static void note(looper_t *l, int pos, int dur, uint8_t ch, int n, int vel)
{
    if (n < 0 || n > 127) return;
    if (!room(l, 2)) { cut = true; return; }
    looper_insert(l, (uint16_t)(pos % l->length), ch, (uint8_t)n, (uint8_t)clampi(vel, 1, 127));
    looper_insert(l, (uint16_t)((pos + dur) % l->length), ch, (uint8_t)n, 0);
}

static void compose(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed, int sparse, const gen_opts_t *o);

const gen_opts_t GEN_DEFAULTS = { GEN_CHORDS_MELODY, 50, 50, 0, GEN_EUCLID };

bool gen_generate(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed)
{
    return gen_generate_opts(l, t, chord, ch, seed, &GEN_DEFAULTS);
}

bool gen_generate_opts(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed, const gen_opts_t *o)
{
    looper_replace_channel(l, ch);                   /* only this channel's part goes; the others keep playing */
    int start = l->n;                                /* the new part is appended after the other channels' events */
    int bars = l->length / BAR; if (bars < 1) bars = 1;
    int unique = bars > 4 ? 4 : bars, reps = bars / unique;
    /* compose up to 4 bars, sparser until the whole loop (repeats included) fits in the memory left */
    for (int sparse = 0; sparse < 3; sparse++) {
        l->n = (uint16_t)start; cut = false;
        compose(l, t, chord, ch, seed, sparse, o);
        if (!cut && start + (l->n - start) * reps <= LOOP_MAX_EVENTS - 8) break;
    }
    int base = l->n - start;                         /* repeat the composed bars to fill the loop: one copy per */
    for (int rep = 1; rep < reps; rep++) {           /* block, and only whole blocks, so every note-on keeps its off */
        if (!room(l, base)) { cut = true; break; }
        for (int i = 0; i < base; i++) {
            loop_ev_t e = l->ev[start + i];
            looper_insert(l, (uint16_t)((e.pos + (uint32_t)rep * (uint32_t)unique * BAR) % l->length), e.ch, e.note, e.vel);
        }
    }
    looper_new_pass(l);                              /* still recording: what is played next is a part of its own */
    return !cut;
}

/* note length option: a share of the gap to the next hit (always ending before it, so a voice never overlaps itself) */
static int len_scaled(int gap, int length)
{
    int d = gap * (15 + 85 * length / 100) / 100;
    if (d > gap - 2) d = gap - 2;
    return d < 6 ? 6 : d;
}
/* hit pattern of a part on the 16 steps of a bar */
static bool hit(int rhythm, bool melody, int k, int n, int s, int rot)
{
    switch (rhythm) {
    case GEN_STRAIGHT:   return melody ? (s % 2 == 0 && (s / 2) % 8 < k) || s % 4 == 0 : s % (k >= 3 ? 4 : 8) == 0;
    case GEN_SYNCOPATED: return melody ? arp_euclid_hit((uint8_t)k, 16, (uint16_t)((s + rot + 1) % 16)) && s % 4 != 0
                                       : (s == 0 || s == 3 || s == 6 || s == 10 || (k >= 3 && (s == 8 || s == 13)));
    default:             return arp_euclid_hit((uint8_t)k, (uint8_t)n, (uint16_t)((s + rot) % n));
    }
}

static void compose(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed, int sparse, const gen_opts_t *o)
{
    r = seed | 1;
    static const uint8_t CK[] = { 3, 2, 5, 3, 4 }, CN[] = { 8, 8, 16, 16, 16 };
    int ci = rr(5), ck = CK[ci], cn = CN[ci], crot = rr(3);
    int mk = 5 + rr(5), mrot = rr(4);
    if (sparse >= 1) { ck = 2; cn = 8; mk = mk > 6 ? 6 : mk; }          /* fewer stabs, shorter phrases */
    if (sparse >= 2) { ck = 1; cn = 8; mk = 4; }
    if (o->density != 50) {                          /* more or fewer hits than the mk3 amount */
        int dd = ((int)o->density - 50) / 12;
        ck = clampi(ck + dd, 1, cn - 1); mk = clampi(mk + 2 * dd, 1, 15);
    }
    bool chords = o->voices != GEN_MONO, melody = o->voices != GEN_POLY;
    int shift = 12 * clampi(o->reg, -2, 2);
    int bars = l->length / BAR; if (bars < 1) bars = 1;
    int unique = bars > 4 ? 4 : bars;               /* compose up to 4 bars, then repeat them */
    int steps = l->length < BAR ? l->length / STEP : 16;
    int pad = 0, deg = 7;
    for (int b = 0; b < unique; b++) {
        int bar0 = b * BAR;
        if (b > 0) { int np; do np = rr(8); while (np == pad); pad = np; }   /* one chord per bar, start on pad 1 */
        uint8_t cnotes[8]; int nc = chord(pad, cnotes);
        /* chord stabs on the euclidean hits */
        int hits[16], nh = 0;
        for (int s = 0; s < steps; s++) if (hit(o->rhythm, false, ck, cn, s, crot)) hits[nh++] = s;
        if (nh == 0 && o != &GEN_DEFAULTS) hits[nh++] = 0;      /* very sparse + a short loop: still one chord */
        for (int h = 0; h < nh && chords; h++) {
            int next = h + 1 < nh ? hits[h + 1] : steps;
            int dur = (next - hits[h]) * STEP - 12; if (dur < STEP) dur = STEP;
            if (o->length != 50) dur = len_scaled((next - hits[h]) * STEP, o->length);
            int vel = 88 + rr(14) - (hits[h] % 4 ? 12 : 0);
            for (int i = 0; i < nc; i++) note(l, bar0 + hits[h] * STEP, dur, ch, cnotes[i] + shift, vel);
        }
        /* melody: random walk in the scale over the chord, on its own euclidean rhythm */
        if (nc) { int q = quantize(t, cnotes[0]); if (b == 0) deg = note_to_degree(t, q) + scale_size(t->scale); }
        nh = 0;
        for (int s = 0; s < steps; s++) if (hit(o->rhythm, true, mk, 16, s, mrot)) hits[nh++] = s;
        if (nh == 0 && !chords) hits[nh++] = 0;                /* a mono line always has a note */
        static const int8_t WALK[] = { -2, -1, -1, 0, 1, 1, 2, 3, -3, 1 };
        for (int h = 0; h < nh && melody; h++) {
            if (rr(100) < 18) continue;              /* breathe */
            deg += WALK[rr(10)];
            int n = t->root + scale_degree_offset(t->scale, deg);
            while (n > 86) { deg -= scale_size(t->scale); n -= 12; }
            while (n < 64) { deg += scale_size(t->scale); n += 12; }
            int next = h + 1 < nh ? hits[h + 1] : steps;
            int dur = (next - hits[h]) * STEP; dur = dur > 2 * STEP ? 2 * STEP : dur - 4;
            if (dur < 12) dur = 12;
            if (o->length != 50) dur = len_scaled((next - hits[h]) * STEP, o->length);
            note(l, bar0 + hits[h] * STEP, dur, ch, n + shift, 72 + rr(26) + (hits[h] % 4 == 0 ? 14 : 0));
        }
    }
}

/* matching note-off for the note-on at index i: first off of the same note/channel after it, circularly, within the
 * same recording pass (a pass can be undone on its own, so a pair must never straddle two passes) */
static int pair_off(const looper_t *l, int i)
{
    const loop_ev_t *on = &l->ev[i]; int best = -1, bestd = 1 << 30;
    for (int j = 0; j < l->n; j++) {
        const loop_ev_t *e = &l->ev[j];
        if (e->vel || e->note != on->note || e->ch != on->ch || e->layer != on->layer) continue;
        int d = ((int)e->pos - (int)on->pos + l->length) % l->length;
        if (d == 0) d = l->length;
        if (d < bestd) { bestd = d; best = j; }
    }
    return best;
}

void gen_mutate(looper_t *l, const theory_cfg_t *t, uint8_t ch, int percent, uint32_t seed)
{
    r = seed | 1;
    looper_release_channel(l, ch);                   /* release this channel's sounding notes before editing pitches */
    for (int i = 0; i < l->n; i++) {
        loop_ev_t *e = &l->ev[i];
        /* other channels stay as they are; hidden events (undone, may come back) carry LOOP_HIDDEN so never match */
        if (!e->vel || e->ch != ch || rr(100) >= percent) continue;
        int off = pair_off(l, i);
        int kind = off < 0 ? 2 : rr(3);              /* no note-off found: only touch the velocity */
        switch (kind) {
        case 0: {                                    /* a scale step up or down */
            int q = quantize(t, e->note), d = note_to_degree(t, q) + (rr(2) ? 1 : -1);
            int n = clampi(t->root + scale_degree_offset(t->scale, d), 24, 108);
            e->note = (uint8_t)n; l->ev[off].note = (uint8_t)n;
            break; }
        case 1: {                                    /* nudge by a 1/16, keeping the length */
            int sh = rr(2) ? STEP : -STEP;
            e->pos = (uint16_t)((e->pos + l->length + sh) % l->length);
            l->ev[off].pos = (uint16_t)((l->ev[off].pos + l->length + sh) % l->length);
            break; }
        default:                                     /* new velocity */
            e->vel = (uint8_t)clampi(e->vel + rr(51) - 25, 20, 127);
            break;
        }
    }
    l->edits++;
}
