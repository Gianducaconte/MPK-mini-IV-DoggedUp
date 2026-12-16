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
/* Change about `percent` % of channel ch's notes: a scale step, a 1/16 nudge, or a new velocity. */
void gen_mutate(looper_t *l, const theory_cfg_t *t, uint8_t ch, int percent, uint32_t seed);
