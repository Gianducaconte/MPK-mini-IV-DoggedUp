#include "settings.h"
#include "theory.h"
#include "arp.h"
#include <string.h>
#include <stddef.h>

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

/* ------------------------------------------------------------------ saved fields. Never renumber; new fields take new ids.
 * A field is `count` values of `size` bytes, `stride` apart (so one attribute of the per-track generator settings is a
 * field of its own, and gen_opts_t may grow without breaking old backups). */
typedef struct { uint8_t id, kind, size, count; uint16_t off, stride; } sfield_t;
#define FV(id, k, f)    { id, k, sizeof(((settings_t *)0)->f), 1, offsetof(settings_t, f), 0 }
#define FA(id, k, f)    { id, k, sizeof(((settings_t *)0)->f[0]), TRACKS, offsetof(settings_t, f), sizeof(((settings_t *)0)->f[0]) }
#define FG(id, a)       { id, SK_SETUP, sizeof(((gen_opts_t *)0)->a), TRACKS, offsetof(settings_t, gen) + offsetof(gen_opts_t, a), sizeof(gen_opts_t) }
static const sfield_t FIELDS[] = {
    FV(1, SK_PATTERN, root), FV(2, SK_PATTERN, sound), FV(3, SK_PATTERN, voicing), FV(4, SK_PATTERN, scale_chords),
    FV(5, SK_GLOBAL, keymap), FV(6, SK_GLOBAL, octave), FV(7, SK_GLOBAL, pad_octave),
    FA(8, SK_SETUP, track_ch),
    FV(9, SK_SETUP, arp_on), FV(10, SK_SETUP, arp_mode), FV(11, SK_SETUP, arp_rate), FV(12, SK_SETUP, arp_gate),
    FV(13, SK_SETUP, arp_swing), FV(14, SK_SETUP, arp_octaves), FV(15, SK_SETUP, arp_latch),
    FV(16, SK_SETUP, arp_ratchet), FV(17, SK_SETUP, arp_accent),
    FV(18, SK_SETUP, note_repeat), FV(19, SK_SETUP, repeat_rate), FV(20, SK_GLOBAL, full_level), FV(21, SK_GLOBAL, vel_curve),
    FV(22, SK_PATTERN, bpm), FV(23, SK_GLOBAL, clock_src), FV(24, SK_GLOBAL, clock_out), FV(25, SK_GLOBAL, din_out),
    FV(26, SK_GLOBAL, clk_in), FV(27, SK_GLOBAL, clk_in_ppqn), FV(28, SK_GLOBAL, clk_jack_out), FV(29, SK_GLOBAL, clk_out_ppqn),
    FV(30, SK_PATTERN, fx_drift), FV(31, SK_PATTERN, fx_echo), FV(32, SK_PATTERN, fx_octaver), FV(33, SK_PATTERN, fx_strum),
    FV(34, SK_PATTERN, fx_ratchet), FV(35, SK_PATTERN, fx_gate), FV(36, SK_PATTERN, fx_harmony), FV(37, SK_PATTERN, fx_shift),
    FV(38, SK_PATTERN, fx_speed), FV(39, SK_PATTERN, fx_accent),
    FV(40, SK_PATTERN, loop_len), FV(41, SK_GLOBAL, metronome),
    FG(42, voices), FG(43, length), FG(44, density), FG(45, reg), FG(46, rhythm),
    FA(47, SK_SETUP, gen_mut), FA(48, SK_SETUP, gen_evolve),
    FV(49, SK_PATTERN, fx_bloom), FA(50, SK_PATTERN, track_len),
};
#define NFIELDS (int)(sizeof FIELDS / sizeof FIELDS[0])
static uint8_t *at(settings_t *s, const sfield_t *f, int i) { return (uint8_t *)s + f->off + (size_t)i * f->stride; }

int settings_pack(uint8_t *out, int max, uint8_t kinds)
{
    int k = 0;
    for (int n = 0; n < NFIELDS; n++) {
        const sfield_t *f = &FIELDS[n];
        if (!(f->kind & kinds)) continue;
        int len = f->size * f->count;
        if (k + 2 + len > max) return -1;
        out[k++] = f->id; out[k++] = (uint8_t)len;
        for (int i = 0; i < f->count; i++) { memcpy(out + k, at(&S, f, i), f->size); k += f->size; }
    }
    return k;
}

bool settings_unpack(const uint8_t *in, int len, uint8_t kinds)
{
    for (int k = 0; k + 2 <= len; ) {
        uint8_t id = in[k], n = in[k + 1];
        if (k + 2 + n > len) return false;
        for (int j = 0; j < NFIELDS; j++) {
            const sfield_t *f = &FIELDS[j];
            if (f->id != id || !(f->kind & kinds)) continue;
            for (int i = 0; i < f->count && (i + 1) * f->size <= n; i++) memcpy(at(&S, f, i), in + k + 2 + i * f->size, f->size);
        }
        k += 2 + n;
        if (k == len) return true;
    }
    return len == 0;
}

void settings_copy_kinds(settings_t *d, const settings_t *s, uint8_t kinds)
{
    for (int n = 0; n < NFIELDS; n++) {
        const sfield_t *f = &FIELDS[n];
        if (f->kind & kinds) for (int i = 0; i < f->count; i++) memcpy(at(d, f, i), at((settings_t *)s, f, i), f->size);
    }
}
