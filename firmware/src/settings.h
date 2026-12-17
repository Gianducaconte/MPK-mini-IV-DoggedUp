/* MPK mini IV DoggedUp: settings. Three kinds, saved in flash by project.c: device-wide ones (the menu: keys, velocity,
 * clock and MIDI routing, octaves), the pattern's sound and bars, and everything else, which belongs to the project. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "gen.h"

typedef enum { VEL_SOFT = 0, VEL_LINEAR, VEL_HARD, VEL_FIXED, VEL_CURVE_COUNT } vel_curve_t;
typedef enum { CLK_AUTO = 0, CLK_INTERNAL, CLK_SRC_COUNT } clock_src_t;
enum { TRACKS = 16, CH_OFF = 16 };                   /* a track's channel: 0..15, or CH_OFF */

typedef struct {
    /* sound */
    uint8_t  root, sound, voicing, scale_chords;     /* sound: scales first, then styles (app.c) */
    uint8_t  keymap;                                 /* KEYMAP_CHROMATIC (default), KEYMAP_SPREAD, KEYMAP_WHITE */
    int8_t   octave, pad_octave;
    /* tracks: the MIDI channel each of the project's 16 tracks plays on */
    uint8_t  track_ch[TRACKS];
    /* arp and repeat */
    uint8_t  arp_on, arp_mode, arp_rate, arp_gate, arp_swing, arp_octaves, arp_latch, arp_ratchet, arp_accent;
    uint8_t  note_repeat, repeat_rate, full_level, vel_curve;
    /* tempo and clock */
    uint16_t bpm;
    uint8_t  clock_src, clock_out, din_out;
    uint8_t  clk_in, clk_in_ppqn;                    /* clock-in jack (TE1 pin 4): off/on; 0=4,1=1,2=2,3=24 PPQN */
    uint8_t  clk_jack_out, clk_out_ppqn;             /* clock-out jack (TE1 pin 2): off/on; rate as above */
    /* MIDI effects (fx.h) */
    uint8_t  fx_drift, fx_echo, fx_octaver, fx_strum, fx_ratchet, fx_gate, fx_harmony;
    int8_t   fx_shift;
    uint8_t  fx_speed, fx_accent;                    /* loop speed 0 half / 1 normal / 2 double; accent on/off */
    /* looper */
    uint8_t  loop_len, metronome;                    /* index in LOOP_LENS */
    /* generator, per track (hold the (+) button) */
    gen_opts_t gen[TRACKS];
    uint8_t  gen_mut[TRACKS];                        /* mutate amount, % of the notes */
    uint8_t  gen_evolve[TRACKS];                     /* evolve rate: index in EVOLVE_LAPS (every 1, 2, 4, 8 loops) */
} settings_t;

extern settings_t S;
void settings_defaults(void);
void settings_copy_globals(settings_t *dst, const settings_t *src);   /* the device-wide fields */
void settings_copy_pattern(settings_t *dst, const settings_t *src);   /* root, sound, voicing, chord type, bars */
