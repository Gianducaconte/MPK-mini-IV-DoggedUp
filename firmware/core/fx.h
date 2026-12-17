/* OPENMPK3 — MIDI effects stage. Sits between every note source and MIDI out.
 * Note-on chain: [loop/arp only: Density, Euclidean filter] -> [loop only: Scale shift] -> Pitch drift -> Harmony -> Octaver
 *                -> Bloom layers -> Strum (chord groups) -> outputs -> Spiral echo + Ratchet. Trance gate chops sustained
 *                outputs; Bloom at its top adds sparkles on the sixteenths. Bloom follows open-mpk4 by giusmarci (MIT). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "theory.h"

enum { FXS_LIVE = 0, FXS_ARP = 1, FXS_LOOP = 2 };            /* where a note comes from */
enum { OCT_OFF = 0, OCT_UP1, OCT_DOWN1, OCT_UP2, OCT_DOWN2, OCT_BOTH, OCT_COUNT };
enum { GATE_PATTERNS = 9, EUCLID_PRESETS = 8, FX_BLOOM_MAX = 4 };
/* the mod wheel's effect: one setting, over the ones below, for one track only (its live notes and its loop) */
enum { FXW_NONE = 0, FXW_DRIFT, FXW_SHIFT, FXW_ECHO, FXW_HARMONY, FXW_OCTAVER, FXW_RATCHET, FXW_GATE, FXW_BLOOM };
#define FX_NO_TRACK 0xFF
enum { HARM_OFF = 0, HARM_3RD, HARM_4TH, HARM_5TH, HARM_6TH, HARM_3RD_DN, HARM_4TH_DN, HARM_TRIAD, HARM_COUNT };
extern const char *const HARMONY_NAMES[HARM_COUNT];
extern const char *const OCTAVER_NAMES[OCT_COUNT];
extern const char *const GATE_NAMES[GATE_PATTERNS];
uint16_t fx_gate_bits(uint8_t gate);          /* the trance gate's 16 steps, bit 0 first (for the screen) */
extern const char *const EUCLID_NAMES[EUCLID_PRESETS];

typedef void (*fx_out_fn)(uint8_t ch, uint8_t note, uint8_t vel);   /* vel 0 = off */

typedef struct {
    uint8_t drift;      /* pitch drift: max scale steps 0..7 */
    int8_t  shift;      /* scale shift for loop notes: -7..+7 scale steps */
    uint8_t echo;       /* spiral echo repeats 0..7 */
    uint8_t harmony;    /* HARM_*: shadow voice(s) in the scale */
    uint8_t octaver;    /* OCT_* */
    uint8_t strum_ms;   /* 0..60 per note */
    uint8_t ratchet;    /* extra repeats per note 0..4 */
    uint8_t gate;       /* trance gate pattern 0 (off)..8 */
    uint8_t thin;       /* density: % of loop/arp notes removed 0..100 */
    uint8_t euclid;     /* euclidean filter preset 0 (off)..7 */
    uint8_t accent;     /* accent pattern on loop/arp velocities: downbeats strong, 16ths ghosted */
    uint8_t bloom;      /* layers over each note 0..FX_BLOOM_MAX: 1 octave, 2 + fifth over it, 3 + ninth, 4 + sparkles */
    uint8_t wheel_track, wheel_fx;   /* the wheel: on this track (FX_NO_TRACK: none), this setting (FXW_*) ... */
    int8_t  wheel_val;               /* ... set to this, for its notes only */
    const theory_cfg_t *theory;
    uint32_t echo_ms, ratchet_ms;   /* set by the app from the tempo */
    uint8_t step16;     /* current 1/16 step within the bar (0..15), set by the app */
    fx_out_fn out;
} fx_cfg_t;

void fx_init(fx_cfg_t *cfg);
void fx_note(uint8_t ch, uint8_t note, uint8_t vel, uint32_t now, uint8_t from);   /* vel 0 = off */
void fx_note_trk(uint8_t trk, uint8_t ch, uint8_t note, uint8_t vel, uint32_t now, uint8_t from);   /* from a track:
                                                                                   the wheel's track gets its effect */
void fx_group_begin(void);                  /* notes until fx_group_end() form one chord (strummed) */
void fx_group_end(uint32_t now);
void fx_step16(uint8_t step, uint32_t now); /* call on every 1/16 boundary (trance gate) */
void fx_poll(uint32_t now);                 /* call often: fires scheduled notes */
void fx_panic(void);                        /* release everything the stage started */
uint16_t fx_sounding(void);                 /* pitch classes (bit 0 = C) the output is holding on, any channel */
