/* OPENMPK3 — generative tools for the looper (inspired by rule-based sequencers like the Torso T1). */
#pragma once
#include <stdint.h>
#include "looper.h"
#include "theory.h"

typedef int (*gen_chord_fn)(int pad, uint8_t *out);   /* the current pad chords (style or scale) */

/* Write a new idea on channel ch, replacing only that channel's part (the other channels stay as they are): pad
 * chords on a Euclidean rhythm + a melody walking the scale. The idea is a recording pass of its own, so undo can take
 * it alone. Returns false if it didn't all fit in the event memory left by the other channels. */
bool gen_generate(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed);

/* Options (MPK mini IV). gen_generate() = all defaults, the mk3 behaviour. */
enum { GEN_CHORDS_MELODY = 0, GEN_MONO, GEN_POLY, GEN_VOICES_COUNT };     /* both parts / melody only / chords only */
enum { GEN_EUCLID = 0, GEN_STRAIGHT, GEN_SYNCOPATED, GEN_RHYTHM_COUNT };
typedef struct {
    uint8_t voices;     /* GEN_* */
    uint8_t length;     /* note length 0..100 %: 0 short, 100 long (legato); 50 = the mk3 lengths */
    uint8_t density;    /* 0..100 %: fewer or more notes; 50 = the mk3 amount */
    int8_t  reg;        /* register, octaves -2..+2 */
    uint8_t rhythm;     /* GEN_EUCLID (mk3), GEN_STRAIGHT, GEN_SYNCOPATED */
} gen_opts_t;
extern const gen_opts_t GEN_DEFAULTS;
bool gen_generate_opts(looper_t *l, const theory_cfg_t *t, gen_chord_fn chord, uint8_t ch, uint32_t seed, const gen_opts_t *o);
/* Change about `percent` % of channel ch's notes: a scale step, a 1/16 nudge, or a new velocity. */
void gen_mutate(looper_t *l, const theory_cfg_t *t, uint8_t ch, int percent, uint32_t seed);
