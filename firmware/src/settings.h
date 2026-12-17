/* MPK mini IV DoggedUp: settings. Three kinds, saved in flash by project.c: device-wide ones (the menu: keys, velocity,
 * clock and MIDI routing, octaves), each pattern's own (key, scale or style, voicing, chord type, bars, tempo, MIDI
 * effects), and the setup the 16 patterns share (track channels, generator, arp). */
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
    uint8_t  fx_bloom;                               /* bloom layers 0..FX_BLOOM_MAX (the mod wheel plays it) */
    /* looper */
    uint8_t  loop_len, metronome;                    /* index in LOOP_LENS */
    uint8_t  track_len[TRACKS];                      /* a track's own bars: 0 = the pattern's, n = LOOP_LENS[n - 1] */
    /* generator, per track (hold the (+) button) */
    gen_opts_t gen[TRACKS];
    uint8_t  gen_mut[TRACKS];                        /* mutate amount, % of the notes */
    uint8_t  gen_evolve[TRACKS];                     /* evolve rate: index in EVOLVE_LAPS (every 1, 2, 4, 8 loops) */
} settings_t;

extern settings_t S;
void settings_defaults(void);
/* Saved settings are numbered fields (id, length, bytes), not a copy of the struct: a later firmware reads what it knows
 * and keeps its defaults for the rest, so a project backup still loads after an update. Ids never change meaning. */
enum { SK_GLOBAL = 1, SK_SETUP = 2, SK_PATTERN = 4 };     /* device-wide (menu), shared by the patterns, each pattern's */
int  settings_pack(uint8_t *out, int max, uint8_t kinds);          /* fields of these kinds; bytes written, -1 = no room */
bool settings_unpack(const uint8_t *in, int len, uint8_t kinds);    /* into S; unknown ids skipped; false = malformed */
void settings_copy_kinds(settings_t *dst, const settings_t *src, uint8_t kinds);
#define settings_copy_globals(d, s) settings_copy_kinds((d), (s), SK_GLOBAL)
#define settings_copy_pattern(d, s) settings_copy_kinds((d), (s), SK_PATTERN)   /* key, sound, voicing, chords, bars, tempo, effects */
