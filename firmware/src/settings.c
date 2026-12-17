#include "settings.h"
#include "theory.h"
#include "arp.h"
#include <string.h>

settings_t S;

void settings_defaults(void)
{
    memset(&S, 0, sizeof S);
    S.keymap = KEYMAP_CHROMATIC;                     /* a normal keyboard unless chosen otherwise (Global menu) */
    for (int t = 0; t < TRACKS; t++) S.track_ch[t] = (uint8_t)t;   /* track n plays on channel n */
    S.arp_mode = ARP_UP; S.arp_rate = 4; S.arp_gate = 60; S.arp_swing = 50; S.arp_octaves = 1; S.arp_ratchet = 1;
    S.repeat_rate = 4;
    S.vel_curve = VEL_LINEAR;
    S.bpm = 120;
    S.clock_src = CLK_AUTO;
    S.din_out = 1;
    S.clk_in = 1; S.clk_in_ppqn = 0;                 /* follow a clock on the jack as soon as one arrives, 4 PPQN */
    S.clk_jack_out = 1; S.clk_out_ppqn = 0;          /* clock out on the jack, 4 PPQN, 5 ms pulses */
    S.fx_speed = 1;
    S.loop_len = 2;                                  /* 2 bars, as the mk3 */
    for (int t = 0; t < TRACKS; t++) { S.gen[t] = GEN_DEFAULTS; S.gen_mut[t] = 15; S.gen_evolve[t] = 1; }
}

void settings_copy_globals(settings_t *d, const settings_t *s)
{
    d->keymap = s->keymap; d->octave = s->octave; d->pad_octave = s->pad_octave; d->full_level = s->full_level;
    d->vel_curve = s->vel_curve; d->clock_src = s->clock_src; d->clock_out = s->clock_out; d->din_out = s->din_out;
    d->clk_in = s->clk_in; d->clk_in_ppqn = s->clk_in_ppqn; d->clk_jack_out = s->clk_jack_out; d->clk_out_ppqn = s->clk_out_ppqn;
    d->metronome = s->metronome;
}

void settings_copy_pattern(settings_t *d, const settings_t *s)
{
    d->root = s->root; d->sound = s->sound; d->voicing = s->voicing; d->scale_chords = s->scale_chords; d->loop_len = s->loop_len;
}
