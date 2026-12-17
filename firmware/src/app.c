/* MPK mini IV DoggedUp: the application (build 0.13). Ported from OPENMPK3's app.c with the IV mapping
 * (.codex/MAPPING.md draft 10): keys (chromatic by default, or the scale), 16 chord pads (BANK B = colour versions of
 * chords 1-8), 16 tracks each on its own MIDI channel, arp, note repeat, tempo, MIDI effects, and the looper: every track
 * records its own part; (+) generates a new part on the current track with that track's generator settings, SHIFT + (+)
 * mutates it, holding (+) shows the settings (pad 1 = evolve). 16 patterns live in flash (project.c): SHIFT + pad
 * switches pattern at the loop end, SHIFT + OCT- sets the tracks' channels; everything is saved by itself when the loop
 * stops. Sets of 16 patterns are kept on the computer (tools/mpk_patterns.py). */
#include "app.h"
#include "board.h"
#include "settings.h"
#include "tempo.h"
#include "packs.h"
#include "fx.h"
#include "midi.h"
#include "looper.h"
#include "gen.h"
#include "project.h"
#include "flash.h"
#include "backup.h"
#include <stdio.h>
#include <string.h>

ui_state_t U;
theory_cfg_t T;
uint8_t g_scale, g_pack;
arp_t ARP;
looper_t LOOP;
static looper_t SNAP;                                /* the loop before the last generate / mutate / paste (UNDO swaps) */

const uint16_t LOOP_LENS[LOOP_LEN_COUNT] = { LOOP_BAR / 2, LOOP_BAR, 2 * LOOP_BAR, 4 * LOOP_BAR, 8 * LOOP_BAR, 16 * LOOP_BAR };
const char *const LOOP_LEN_NAMES[LOOP_LEN_COUNT] = { "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" };
const uint8_t EVOLVE_LAPS[4] = { 1, 2, 4, 8 };
static const char *const VOICES_NAMES[GEN_VOICES_COUNT] = { "Chords+mel", "Mono", "Poly" };
static const char *const RHYTHM_NAMES[GEN_RHYTHM_COUNT] = { "Euclid", "Straight", "Syncop." };

static const char *const ONOFF[] = { "Off", "On" };
static const char *const VEL_NAMES[] = { "Soft", "Linear", "Hard", "Fixed" };
static const char *const KEYMAP_NAMES[] = { "In scale", "White keys", "Chromatic" };
static const char *const CLK_NAMES[] = { "Auto", "Internal" };
static const char *const PPQN_NAMES[] = { "4 PPQN", "1 PPQN", "2 PPQN", "24 PPQN" };
static const uint8_t PPQN_DIV[4] = { 6, 24, 12, 1 };   /* 24 PPQN ticks per pulse for 4, 1, 2, 24 PPQN */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void popup(const char *title, const char *value)
{
    snprintf(U.pop_title, sizeof U.pop_title, "%s", title);
    snprintf(U.pop_value, sizeof U.pop_value, "%s", value);
    U.pop_tag[0] = 0;
    U.pop_kind = POP_TEXT; U.pop_knob = -1;
    U.pop_until = g_ms + 1200;
}
/* something happened (cleared, saved, reloaded, copied, a problem): a card over the screen */
static void notify(uint8_t kind, const char *title, const char *detail)
{
    U.notify_kind = kind;
    snprintf(U.notify_title, sizeof U.notify_title, "%s", title);
    snprintf(U.notify_detail, sizeof U.notify_detail, "%s", detail);
    U.notify_since = g_ms; U.notify_until = g_ms + 1500;
}
static void popup_fx(uint8_t fx, int8_t knob)       /* an effect changed: its picture (knob -1 = from the mod wheel) */
{
    popup("", ""); U.pop_kind = POP_FX; U.pop_fx = fx; U.pop_knob = knob;
}

/* ------------------------------------------------------------------ sound: one list, the scales first, then the styles */
int  sound_count(void) { return (SCALE_COUNT - 1) + PACK_COUNT; }
bool sound_is_style(int s) { return s >= SCALE_COUNT - 1; }
const char *sound_name(int s) { return sound_is_style(s) ? PACKS[s - (SCALE_COUNT - 1)].name : SCALES[s].name; }
static void apply_sound(void)
{
    if (S.sound >= sound_count()) S.sound = 0;
    if (sound_is_style(S.sound)) { g_pack = (uint8_t)(S.sound - (SCALE_COUNT - 1)); g_scale = PACKS[g_pack].scale; }
    else { g_pack = NO_PACK; g_scale = S.sound; }
}

/* ------------------------------------------------------------------ output: effects stage -> MIDI */
static void note_out(uint8_t ch, uint8_t n, uint8_t v)
{
    if (ch >= 16) return;
    if (v) midi3((uint8_t)(0x90 | ch), n, v);
    else   midi3((uint8_t)(0x80 | ch), n, 0);
}
static fx_cfg_t FX = { .out = note_out };
static uint8_t cur_ch(void) { return S.track_ch[U.track]; }   /* CH_OFF = this track sends nothing */

static void loop_start(void);
static void popup_track(const char *title, const char *value);
static bool pattern_persist(void);
static void pattern_apply(int pat);
static void edit_open(void);
static void edit_close(void);
static void pattern_select(int pat);
static void meta_apply(const pat_meta_t *m);
static void do_copy_paste(void);
static void do_mutate(bool all);
static uint8_t evolve_laps[16];                     /* loops counted since each track last evolved */
/* what the player does on a track: sounds on the track's channel, and gets recorded (the loop stores the track) */
static uint8_t live_from = FXS_LIVE;
static void live_note(uint8_t track, uint8_t n, uint8_t v)
{
    if (v && U.rec_armed) {                          /* armed: the first note starts the loop and the recording */
        U.rec_armed = false;
        tempo_restart();
        loop_start();
        looper_record(&LOOP, true);
    }
    uint8_t ch = S.track_ch[track & 15];
    if (ch < 16) fx_note_trk(track & 15, ch, n, v, g_ms, live_from);
    bool was_full = LOOP.full;
    looper_input(&LOOP, track, n, v);
    if (LOOP.full && !was_full) popup("LOOP FULL", "not recording");
}
static void loop_out(uint8_t track, uint8_t n, uint8_t v, void *ctx)
{
    (void)ctx;
    uint8_t ch = S.track_ch[track & 15];
    if (ch < 16) fx_note_trk(track & 15, ch, n, v, g_ms, FXS_LOOP);
}
static void arp_out(uint8_t n, uint8_t v, bool on, void *ctx)
{
    (void)ctx; live_from = FXS_ARP; live_note(U.track, n, on ? (v ? v : 1) : 0); live_from = FXS_LIVE;
}

/* ------------------------------------------------------------------ voices: remember exactly what each key/pad sent
 * (and on which track, so a release goes where the note started) */
typedef struct { uint8_t notes[8], n, ch, vel; bool to_arp, held; } voice_t;   /* ch = track */
static voice_t kv[25], pv[16];

static void voice_start(voice_t *v, const uint8_t *notes, int n, uint8_t ch, uint8_t vel, bool to_arp)
{
    v->n = (uint8_t)n; v->ch = ch; v->vel = vel ? vel : 1; v->to_arp = to_arp; v->held = true;
    memcpy(v->notes, notes, (size_t)n);
    if (n > 1 && !to_arp) fx_group_begin();
    for (int i = 0; i < n; i++) { if (to_arp) arp_note_on(&ARP, notes[i], v->vel); else live_note(ch, notes[i], v->vel); }
    if (n > 1 && !to_arp) fx_group_end(g_ms);
}
static void voice_stop(voice_t *v)
{
    if (!v->held) return;
    for (int i = 0; i < v->n; i++) { if (v->to_arp) arp_note_off(&ARP, v->notes[i]); else live_note(v->ch, v->notes[i], 0); }
    v->held = false; v->n = 0;
}
/* ------------------------------------------------------------------ the wheel as a pick (wheel on Strum)
 * The pads fret: a pad held sounds nothing and lays its chord out as six strings, low to high (its notes, then again an
 * octave up). The wheel is the pick: moving it across a string plays that string, upwards from the low one, downwards
 * from the high one; the faster the stroke, the harder. Letting go of the pad mutes the strings. */
static voice_t sv[6];                                /* one voice per string */
static uint8_t str_note[6], str_n;
static int8_t fret_pad = -1;
static uint32_t pick_ms;
static bool pick_mode(void) { return U.wheel_fx == FXV_STRUM; }
static void unfret(void) { for (int i = 0; i < 6; i++) voice_stop(&sv[i]); fret_pad = -1; str_n = 0; U.strings = 0; }
static void fret(int pad, const uint8_t *notes, int n)
{
    unfret();
    uint8_t b[8]; int k = 0;                         /* the chord's notes, once each, low to high */
    for (int i = 0; i < n; i++) {
        int j = k; bool dup = false;
        for (int m = 0; m < k; m++) dup |= b[m] == notes[i];
        if (dup) continue;
        while (j > 0 && b[j - 1] > notes[i]) { b[j] = b[j - 1]; j--; }
        b[j] = notes[i]; k++;
    }
    for (int i = 0; i < 6 && k; i++) { int nn = b[i % k] + 12 * (i / k); if (nn > 127) break; str_note[str_n++] = (uint8_t)nn; }
    fret_pad = (int8_t)pad; U.strings = str_n;
}
static void pick(uint8_t from, uint8_t to)
{
    if (!str_n || from == to) return;
    uint32_t dt = g_ms - pick_ms; pick_ms = g_ms;
    int d = to > from ? to - from : from - to, speed = dt ? d * 1000 / (int)dt : 2000;   /* wheel steps a second */
    uint8_t vel = (uint8_t)clampi(40 + speed / 12, 30, 127);
    bool up = to > from;
    for (int k = 0; k < str_n; k++) {
        int i = up ? k : str_n - 1 - k, at = (i + 1) * 128 / (str_n + 1);   /* string i sits at `at` on the wheel */
        if (up ? !(from < at && to >= at) : !(to < at && from >= at)) continue;
        voice_stop(&sv[i]);
        voice_start(&sv[i], &str_note[i], 1, U.track, vel, false);
        U.pluck_ms[i] = g_ms;
    }
}

bool app_pad_held(void) { for (int i = 0; i < 16; i++) if (pv[i].held) return true; return false; }
static void all_notes_off(void)
{
    unfret();
    for (int i = 0; i < 25; i++) voice_stop(&kv[i]);
    for (int i = 0; i < 16; i++) voice_stop(&pv[i]);
    arp_clear(&ARP);
}

/* Leaving a channel (another track, or this track's channel changed): what is held releases where it started (voices
 * remember), the arp restarts, a bend still held goes back to centre on the old channel, and sustain moves along.
 * Nothing else is sent: the mod wheel stays where it was set (a synth may use CC 1 for its filter, so a "reset to 0"
 * on every track change closed the filter of an OXI Coral), and a channel that was never bent gets no message. */
static bool pedal_down;
static uint16_t bent;                                /* channels left with the pitch wheel away from centre */
static void leave_channel(uint8_t old, uint8_t now)
{
    if (old == now) return;
    arp_clear(&ARP);
    if (old < 16) {
        if (bent >> old & 1) { midi3((uint8_t)(0xE0 | old), 0x00, 0x40); bent &= (uint16_t)~(1u << old); }
        if (pedal_down) midi3((uint8_t)(0xB0 | old), 64, 0);
    }
    if (pedal_down && now < 16) midi3((uint8_t)(0xB0 | now), 64, 127);
}
static void set_track(int t)
{
    t = (t + TRACKS) % TRACKS;
    leave_channel(cur_ch(), S.track_ch[t]);
    U.track = (uint8_t)t;
    looper_new_pass(&LOOP);                          /* recording: each track is a part of its own, so undo takes one */
    U.pop_until = g_ms;                              /* no page of its own: the main screen shows the track */
}
static void set_track_channel(int ch)
{
    uint8_t old = cur_ch();
    all_notes_off();                                 /* held notes and the loop's sounding ones end on the old channel */
    looper_release_channel(&LOOP, U.track);
    S.track_ch[U.track] = (uint8_t)clampi(ch, 0, CH_OFF);
    leave_channel(old, cur_ch());
    popup("TRACK CHANNEL", ""); U.pop_kind = POP_TRACK;
}

/* ------------------------------------------------------------------ pads: 16 chords. BANK B = colour versions of 1-8 */
static uint8_t pad_fn[16];
uint8_t pad_colour_fn(int pad) { return pad_fn[pad & 15]; }

static int name_root(const char *name)               /* "C#m7" -> 1; -1 if no note name */
{
    for (int pc = 11; pc >= 0; pc--) { size_t l = strlen(NOTE_NAMES[pc]); if (!strncmp(name, NOTE_NAMES[pc], l)) return pc; }
    return -1;
}
/* add one colour tone from the scale: the chord root's 7th, else its 9th, else its 6th (never a note outside the scale) */
static int colour_chord(uint8_t *out, int n, int croot, char *name)
{
    if (n <= 0 || n >= 8 || croot < 0) return n;
    uint16_t pcs = 0;
    for (int i = 0; i < n; i++) pcs |= (uint16_t)(1u << (out[i] % 12));
    static const int8_t TRY[] = { 10, 11, 2, 9 };
    int add = -1;
    for (unsigned i = 0; i < sizeof TRY && add < 0; i++) {
        int pc = (croot + TRY[i]) % 12;
        if (in_scale(&T, 60 + pc) && !(pcs >> pc & 1)) add = pc;
    }
    if (add < 0) return n;
    int lo = out[0], hi = out[0];
    for (int i = 1; i < n; i++) { if (out[i] < lo) lo = out[i]; if (out[i] > hi) hi = out[i]; }
    int note = lo + ((add - lo % 12) + 12) % 12;      /* first one above the lowest note */
    if (note <= lo) note += 12;
    if (note > hi + 2 && note - 12 > lo) note -= 12;  /* stay inside the chord's span when possible */
    out[n++] = (uint8_t)note;
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && out[j - 1] > out[j]; j--) { uint8_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    if (name) {                                       /* name it from root position */
        uint8_t rp[8]; int k = 0; pcs |= (uint16_t)(1u << add);
        for (int iv = 0; iv < 12; iv++) if (pcs >> ((croot + iv) % 12) & 1) rp[k++] = (uint8_t)(48 + croot + iv);
        chord_name(rp, k, name);
    }
    return n;
}
static int pad_notes(int pad, uint8_t *out, char *name)
{
    int i = pad & 7, n;
    char nm[16];
    if (g_pack != NO_PACK) n = pack_chord(g_pack, i, S.root, S.voicing, out, nm);
    else if (i < 7) n = scale_chord(g_scale, S.root, i, S.scale_chords, S.voicing, out, nm);   /* I..VII */
    else n = scale_chord(g_scale, S.root, 0, S.scale_chords, VOICE_HIGH, out, nm);              /* I, high */
    if (pad >= 8) n = colour_chord(out, n, name_root(nm), nm);
    if (name) snprintf(name, 16, "%s", nm);
    int k = 0;
    for (int j = 0; j < n; j++) { int v = out[j] + 12 * S.pad_octave; if (v >= 0 && v <= 127) out[k++] = (uint8_t)v; }
    return k;
}
static void compute_pad_colours(void)
{
    for (int p = 0; p < 16; p++) {
        uint8_t notes[8]; char nm[16];
        pad_notes(p, notes, nm);
        int r = name_root(nm), iv = r < 0 ? 0 : (r - S.root + 12) % 12;
        pad_fn[p] = (iv == 7 || iv == 11 || iv == 6) ? 2 : (iv == 2 || iv == 5 || iv == 10 || iv == 1) ? 1 : 0;
    }
}

/* ------------------------------------------------------------------ settings -> engine */
static void sync_all(void)
{
    apply_sound();
    T.root = S.root; T.scale = g_scale; T.keymap = (keymap_t)S.keymap;
    if (S.voicing >= VOICE_COUNT) S.voicing = VOICE_SMOOTH;
    if (S.scale_chords >= F_COUNT) S.scale_chords = F_TRI;
    T.chord_type = CHORD_TRIAD; T.inversion = 0; T.spread = 0;
    ARP.mode = (arp_mode_t)S.arp_mode; ARP.rate = S.arp_rate; ARP.gate = S.arp_gate; ARP.swing = S.arp_swing;
    ARP.octaves = S.arp_octaves; ARP.ratchet = S.arp_ratchet; ARP.euclid_k = 0; ARP.euclid_n = 0;
    ARP.latch = S.arp_latch; ARP.accent = S.arp_accent; ARP.dirty = true;
    FX.drift = S.fx_drift; FX.shift = S.fx_shift; FX.echo = S.fx_echo; FX.octaver = S.fx_octaver; FX.strum_ms = S.fx_strum;
    FX.ratchet = S.fx_ratchet; FX.gate = S.fx_gate; FX.harmony = S.fx_harmony; FX.thin = 0; FX.accent = S.fx_accent ? 1 : 0;
    FX.bloom = S.fx_bloom > FX_BLOOM_MAX ? FX_BLOOM_MAX : S.fx_bloom;
    FX.euclid = 0;
    if (LOOP.length != LOOP_LENS[S.loop_len % LOOP_LEN_COUNT]) looper_set_length(&LOOP, LOOP_LENS[S.loop_len % LOOP_LEN_COUNT]);
    for (int t = 0; t < TRACKS; t++) {               /* tracks of their own length (SHIFT + K7) */
        uint8_t b = S.track_len[t] > LOOP_LEN_COUNT ? 0 : S.track_len[t];
        uint16_t want = b ? LOOP_LENS[b - 1] : 0;
        if (LOOP.tlen[t] != want) looper_set_track_length(&LOOP, (uint8_t)t, want);
    }
    LOOP.quant = 0;
    FX.theory = &T;
    g_din_out = S.din_out;
    compute_pad_colours();
}

static uint8_t curve(uint8_t v)
{
    if (S.full_level) return 127;
    switch (S.vel_curve) {
    case VEL_SOFT: { uint32_t x = (uint32_t)v * 127, r = 0; while ((r + 1) * (r + 1) <= x) r++; return (uint8_t)(r > 127 ? 127 : r); }
    case VEL_HARD: return (uint8_t)(v * v / 127 < 1 ? 1 : v * v / 127);
    case VEL_FIXED: return 100;
    default: return v;
    }
}

/* ------------------------------------------------------------------ keys */
static int key_note(int key) { return 48 + 12 * S.octave + key; }

static void key_shift(int key)                       /* SHIFT + key: the labels printed above the keys */
{
    static const uint8_t BASE[6] = { ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_INCL, ARP_ORDER, ARP_RANDOM };
    static const uint8_t ALT[6]  = { ARP_SCALEWALK, ARP_CONVERGE, ARP_BOUNCE, ARP_PINKY, ARP_THUMB, ARP_CHORD };
    static const uint8_t SWING[6] = { 50, 55, 57, 59, 61, 64 };
    char v[24];
    if (key < 8) { S.arp_rate = (uint8_t)key; popup("ARP RATE", ARP_RATE_NAMES[key]); }
    else if (key < 14) {                             /* press again for the alternative mode */
        int m = key - 8;
        S.arp_mode = (S.arp_mode == BASE[m]) ? ALT[m] : BASE[m];
        popup("ARP MODE", ARP_MODE_NAMES[S.arp_mode]);
    }
    else if (key == 14) { S.arp_mode = ARP_CHORD; popup("ARP MODE", ARP_MODE_NAMES[ARP_CHORD]); }
    else if (key < 19) { S.arp_octaves = (uint8_t)(key - 14); snprintf(v, sizeof v, "%d", S.arp_octaves); popup("ARP OCTAVES", v); }
    else if (key == 19) {                            /* SWING: each press steps through the amounts */
        int i = 0; while (i < 6 && SWING[i] != S.arp_swing) i++;
        S.arp_swing = SWING[(i + 1) % 6]; snprintf(v, sizeof v, "%d%%", S.arp_swing); popup("ARP SWING", v);
    }
    else if (key == 20) { U.pattern_view = true; return; }   /* PATTERN: all 16 tracks on the screen, while it is held */
    else if (key == 21) { if (U.edit_page) edit_close(); else edit_open(); return; }   /* EDIT: every track at once */
    else if (key == 22) { do_mutate(true); return; }
    else if (key == 23) popup("PRINT FX", "coming later");
    else { S.clock_src = (uint8_t)((S.clock_src + 1) % CLK_SRC_COUNT); popup("CLOCK SOURCE", CLK_NAMES[S.clock_src]); }
    sync_all();
}

static void key_on(int key, uint8_t vel)
{
    if (U.shift) { key_shift(key); return; }
    uint8_t note = (uint8_t)(T.keymap == KEYMAP_SPREAD ? spread_key_note(&T, key, S.octave) : map_key_note(&T, key_note(key)));
    voice_stop(&kv[key]);
    voice_start(&kv[key], &note, 1, U.track, curve(vel), S.arp_on);
    U.last_note = note; U.note_until = g_ms + 900;
}
static void key_off(int key)
{
    if (key == 20) U.pattern_view = false;          /* the PATTERN key let go: back to the screen as it was */
    voice_stop(&kv[key]);
}

static void pad_on(int pad, uint8_t vel)
{
    if (U.gen_hold) {                                /* holding (+): pad 1 = evolve this track, pad 2 = accent */
        U.gen_used = true;
        if ((pad & 7) == 0) {
            U.evolve ^= (uint16_t)(1u << U.track); evolve_laps[U.track] = 0;
            popup_track("EVOLVE", (U.evolve >> U.track & 1) ? "On" : "Off");
        } else if ((pad & 7) == 1) { S.fx_accent ^= 1; popup("ACCENT", ONOFF[S.fx_accent]); }
        return;
    }
    if (U.shift) { pattern_select(pad); return; }   /* SHIFT + pad: pattern 1-8, BANK B 9-16 */
    uint8_t notes[8]; char name[16];
    int n = pad_notes(pad, notes, name);
    if (S.full_level) vel = 127;
    voice_stop(&pv[pad]);
    if (pick_mode()) { voice_start(&pv[pad], notes, 0, U.track, 1, false); fret(pad, notes, n); }   /* held, silent */
    else voice_start(&pv[pad], notes, n, U.track, curve(vel), S.arp_on);
    snprintf(U.chord_name, sizeof U.chord_name, "%s", name);
    U.chord_fn = pad_fn[pad];
    U.chord_until = g_ms + 1500;
}

/* ------------------------------------------------------------------ looper transport (OPENMPK3's, unchanged in spirit)
 * The loop position is an accumulator of 96 PPQN units, advanced on every clock tick by 4 (2 at half time, 8 at double
 * time). Loop start, MIDI Start/Continue/SPP set it, so with an external clock the loop stays on the external bars.
 * Stutter remaps it onto a short repeating slice. */
static const uint8_t STUTTER_LEN[5] = { 0, 96, 48, 24, 12 };   /* 96 PPQN units: off, 1/4, 1/8, 1/16, 1/32 */
static uint8_t stutter;
static int32_t loop_acc;
static uint32_t loop_acc_ms, stut_start;
static bool loop_hold;
static int32_t cue_acc; static bool cue_hold;
static uint16_t last_raw;
static uint32_t loop_step(void) { return S.fx_speed == 0 ? 2 : S.fx_speed == 2 ? 8 : 4; }
static int32_t loop_frac(void)
{
    if (loop_hold) return 0;
    uint32_t mpt = tempo_ms_per_tick(); if (!mpt) mpt = 1;
    uint32_t st = loop_step(), frac = (g_ms - loop_acc_ms) * st / mpt; if (frac > st - 1) frac = st - 1;
    return (int32_t)frac;
}
static uint16_t loop_raw_now(void)
{
    int32_t C = looper_cycle(&LOOP), p = (loop_acc + loop_frac()) % C;   /* the round of the longest track */
    return (uint16_t)(p < 0 ? p + C : p);
}
static uint16_t loop_now(void)
{
    uint16_t raw = loop_raw_now();
    if (!stutter) return raw;
    uint32_t C = looper_cycle(&LOOP), L = STUTTER_LEN[stutter], off = ((uint32_t)raw + C - stut_start) % C;
    return (uint16_t)((stut_start + off % L) % C);
}
static void stutter_set(uint8_t s)
{
    if (s == stutter) return;
    uint16_t raw = loop_raw_now();
    if (s) stut_start = (raw / STUTTER_LEN[s]) * STUTTER_LEN[s];
    stutter = s;
    if (!s && LOOP.playing) looper_jump(&LOOP, raw);
}
static void loop_start_at(int32_t acc, bool hold)
{
    if (LOOP.playing) looper_jump(&LOOP, 0); else looper_play(&LOOP, true);
    loop_acc = acc; loop_acc_ms = g_ms; loop_hold = hold; stutter = 0;
    uint16_t now = loop_now();
    last_raw = now;
    LOOP.pos = (uint16_t)((now + looper_cycle(&LOOP) - 1) % looper_cycle(&LOOP));
    looper_advance(&LOOP, now);
}
static void loop_start(void) { loop_start_at(0, false); }
static void loop_seek(int32_t acc, bool hold)
{
    int32_t len = looper_cycle(&LOOP), want = acc % len; if (want < 0) want += len;
    int32_t d = (int32_t)loop_raw_now() - want;
    if (d > len / 2) d -= len; else if (d < -len / 2) d += len;
    int32_t tol = 2 * (int32_t)loop_step();
    if (d < -tol || d > tol) loop_start_at(acc, hold);
}
static void loop_moved(void)
{
    if (!LOOP.playing) return;
    looper_jump(&LOOP, loop_now());
    last_raw = loop_raw_now();
}
static uint16_t loop_channels(void)                  /* MIDI channels the loop and the current track use */
{
    uint16_t m = cur_ch() < 16 ? (uint16_t)(1u << cur_ch()) : 0;
    for (int i = 0; i < LOOP.n; i++)
        if (looper_ev_visible(&LOOP.ev[i])) { uint8_t c = S.track_ch[LOOP.ev[i].ch & 15]; if (c < 16) m |= (uint16_t)(1u << c); }
    return m;
}
static bool track_has_notes(uint8_t t)
{
    for (int i = 0; i < LOOP.n; i++) if (LOOP.ev[i].ch == t) return true;   /* hidden events carry a flag: never match */
    return false;
}
bool app_track_has_notes(int t) { return track_has_notes((uint8_t)(t & 15)); }
static int gen_chord(int pad, uint8_t *out) { char nm[16]; return pad_notes(pad, out, nm); }
/* the generator works on LOOP.length: for a track of its own length, that length for the time of the call */
static uint16_t len_in(uint8_t t) { uint16_t g = LOOP.length; LOOP.length = looper_len_of(&LOOP, t); return g; }
static void evolve_lap(void)                         /* at every loop wrap: evolving tracks change a little */
{
    if (LOOP.recording || !U.evolve) return;
    for (int t = 0; t < TRACKS; t++) {
        if (!(U.evolve >> t & 1) || !track_has_notes((uint8_t)t)) continue;
        if (++evolve_laps[t] < EVOLVE_LAPS[S.gen_evolve[t] & 3]) continue;
        evolve_laps[t] = 0;
        int pct = S.gen_mut[t] / 2; if (pct < 4) pct = 4;
        uint16_t g = len_in((uint8_t)t);
        gen_mutate(&LOOP, &T, (uint8_t)t, pct, g_ms * 2246822519u + LOOP.edits + (uint32_t)t);
        LOOP.length = g;
    }
}
static void loop_update_inner(void)
{
    uint16_t raw = loop_raw_now(), G = LOOP.length;  /* G: the pattern's length; tracks may go round longer */
    if (U.pattern_q >= 0 && raw % G < last_raw % G) {   /* the pattern came round: switch to the queued one there */
        uint16_t C = looper_cycle(&LOOP);
        looper_advance(&LOOP, (uint16_t)((raw - raw % G + C - 1) % C));   /* the old one plays to the boundary */
        int q = U.pattern_q;
        if (pattern_persist()) {                     /* the old one goes to flash (written while this one plays) */
            pattern_apply(q);
            stutter = 0;
            loop_acc = (int32_t)(raw % G) - loop_frac();   /* the new pattern starts on this boundary */
            LOOP.pos = (uint16_t)(looper_cycle(&LOOP) - 1);
            raw = loop_raw_now();
            char v[24]; snprintf(v, sizeof v, "P%d%s", q + 1, looper_empty(&LOOP) ? " (empty)" : ""); popup("PATTERN", v);
        } else U.pattern_q = -1;                     /* memory full: stay (popup from pattern_persist) */
        last_raw = raw;
    }
    if (raw % LOOP.length < last_raw % LOOP.length) evolve_lap();
    last_raw = raw;
    uint16_t now = loop_now(), C = looper_cycle(&LOOP);
    if (stutter && now < LOOP.pos && LOOP.pos - now < C / 2)
        LOOP.pos = (uint16_t)((stut_start + C - 1) % C);
    looper_advance(&LOOP, now);
}
static void loop_update(void)                        /* loop events landing together are strummed as one chord */
{
    if (!LOOP.playing) return;
    fx_group_begin();
    loop_update_inner();
    fx_group_end(g_ms);
}
static void loop_stop(void)
{
    uint16_t chans = loop_channels();
    cue_acc = loop_acc; cue_hold = loop_hold;        /* where SHIFT + PLAY (continue) picks up */
    looper_play(&LOOP, false); stutter = 0; U.pattern_q = -1;
    fx_panic(); midi_panic(chans);
    pattern_persist();
}

/* ------------------------------------------------------------------ undo / redo
 * UNDO takes back the last part (a recording pass, a generated part, a paste, a clear) and REDO (SHIFT + UNDO) brings
 * it back. Generate, mutate and paste keep a copy of the loop as it was (SNAP); UNDO swaps the two, REDO swaps back.
 * Clear and plain parts use the looper's own hidden events. Anything else touched closes the window. */
enum { UNDO_NONE = 0, UNDO_PASS, UNDO_CLEAR, UNDO_SNAP };
static uint8_t undo_kind;
static bool undone;                                  /* the last action is currently taken back */
static uint8_t cleared;                              /* what the last clear took: a track, or CLEARED_ALL */
#define CLEARED_ALL 0xFF
static pat_meta_t snap_meta;                         /* the pattern's settings as they were (reset, reload bring them back) */
static void snap_take(void)
{
    looper_commit(&LOOP);
    looper_new_pass(&LOOP);
    memcpy(SNAP.ev, LOOP.ev, sizeof(loop_ev_t) * LOOP.n);
    SNAP.n = LOOP.n; SNAP.hidden = LOOP.hidden; SNAP.layer = LOOP.layer; SNAP.length = LOOP.length;
    proj_meta_take(&snap_meta, U.evolve);
    undo_kind = UNDO_SNAP; undone = false;
}
static void snap_swap(void)
{
    for (int t = 0; t < TRACKS; t++) looper_release_channel(&LOOP, (uint8_t)t);
    uint16_t n = LOOP.n > SNAP.n ? LOOP.n : SNAP.n;
    for (int i = 0; i < n; i++) { loop_ev_t e = LOOP.ev[i]; LOOP.ev[i] = SNAP.ev[i]; SNAP.ev[i] = e; }
    uint16_t t16 = LOOP.n; LOOP.n = SNAP.n; SNAP.n = t16;
    t16 = LOOP.hidden; LOOP.hidden = SNAP.hidden; SNAP.hidden = t16;
    uint8_t t8 = LOOP.layer; LOOP.layer = SNAP.layer; SNAP.layer = t8;
    LOOP.full = false; LOOP.edits++;
    pat_meta_t now; proj_meta_take(&now, U.evolve);  /* and the settings, both ways */
    meta_apply(&snap_meta); snap_meta = now;
}
static void undo_close(void) { if (undo_kind) { looper_commit(&LOOP); undo_kind = UNDO_NONE; undone = false; } }
static void do_undo(void)
{
    if (undo_kind == UNDO_SNAP && !undone) { snap_swap(); undone = true; popup_track("UNDO", "back as it was"); return; }
    if (undo_kind == UNDO_CLEAR && !undone) { looper_restore(&LOOP); undone = true; popup_track("UNDO", "notes back"); return; }
    if (looper_undo(&LOOP)) { undo_kind = UNDO_PASS; undone = true; popup_track("UNDO", "last part"); }
    else popup("UNDO", "nothing to undo");
}
static void do_redo(void)
{
    if (!undone) { popup("REDO", "nothing to redo"); return; }
    if (undo_kind == UNDO_SNAP) snap_swap();
    else if (undo_kind == UNDO_CLEAR) { if (cleared == CLEARED_ALL) looper_clear_all(&LOOP); else looper_clear_channel(&LOOP, cleared); }
    else looper_restore(&LOOP);
    undone = false;
    popup_track("REDO", "done");
}

/* ------------------------------------------------------------------ generator, mutate, evolve, copy / paste */
static void popup_track(const char *title, const char *value)   /* popup tagged with the track, top right */
{
    popup(title, value); snprintf(U.pop_tag, sizeof U.pop_tag, "T%d", U.track + 1);
}
static void do_generate(void)
{
    snap_take();
    uint16_t g = len_in(U.track);
    bool whole = gen_generate_opts(&LOOP, &T, gen_chord, U.track, g_ms * 2654435761u + LOOP.edits, &S.gen[U.track]);
    LOOP.length = g;
    if (!LOOP.playing) loop_start();
    popup_track(whole ? "GENERATE" : "LOOP FULL", whole ? "new part" : "part cut short");
}
static void do_mutate(bool all)
{
    if (!all && !track_has_notes(U.track)) { popup_track("MUTATE", "track empty"); return; }
    snap_take();
    for (int t = 0; t < TRACKS; t++)
        if ((all || t == U.track) && track_has_notes((uint8_t)t)) {
            uint16_t g = len_in((uint8_t)t);
            gen_mutate(&LOOP, &T, (uint8_t)t, S.gen_mut[t], g_ms * 2246822519u + LOOP.edits + (uint32_t)t);
            LOOP.length = g;
        }
    if (all) popup("MUTATE ALL", "every track varied"); else popup_track("MUTATE", "varied");
}
static void do_clear_track(void)
{
    if (!track_has_notes(U.track)) { popup_track("CLEAR TRACK", "already empty"); return; }
    looper_clear_channel(&LOOP, U.track);
    undo_kind = UNDO_CLEAR; undone = false; cleared = U.track;
    char t[20]; snprintf(t, sizeof t, "Track %d cleared", U.track + 1);
    notify(NOTIFY_CLEARED, t, "UNDO to restore");
}
static void do_clear_pattern(void)                   /* SHIFT + LOOP: a reset. All 16 tracks, and the pattern's settings */
{                                                    /* and effects to their defaults; the channels and the tempo stay */
    snap_take();                                     /* UNDO brings notes and settings back */
    looper_clear(&LOOP);
    uint16_t bpm = S.bpm;
    pat_meta_t fresh; memset(&fresh, 0, sizeof fresh);   /* no fields: every one at its default */
    meta_apply(&fresh);
    S.bpm = bpm;
    stutter_set(0);
    memset(evolve_laps, 0, sizeof evolve_laps);
    loop_moved();
    notify(NOTIFY_CLEARED, "Pattern cleared", "UNDO to restore");
}
#define CLIP_MAX 800
static struct { uint16_t pos; uint8_t note, vel; } clip[CLIP_MAX];
static uint16_t clip_n, clip_len;
static int8_t clip_from = -1;                        /* the track copied from, -1 = nothing copied */
static void do_copy_paste(void)                      /* SHIFT + EDIT key: once = copy the track, again = paste */
{
    if (clip_from < 0 || clip_from == U.track) {
        clip_n = 0; clip_len = looper_len_of(&LOOP, U.track);
        for (int i = 0; i < LOOP.n && clip_n < CLIP_MAX; i++)
            if (LOOP.ev[i].ch == U.track) { clip[clip_n].pos = LOOP.ev[i].pos; clip[clip_n].note = LOOP.ev[i].note; clip[clip_n].vel = LOOP.ev[i].vel; clip_n++; }
        if (!clip_n) { popup_track("COPY TRACK", "track empty"); clip_from = -1; return; }
        clip_from = (int8_t)U.track;
        popup_track("COPY TRACK", "go to a track, press again");
        U.pop_until = g_ms + 3000;
        return;
    }
    snap_take();
    looper_replace_channel(&LOOP, U.track);
    for (int i = 0; i < clip_n && LOOP.n < LOOP_MAX_EVENTS - 8; i++)
        looper_insert(&LOOP, clip[i].pos, U.track, clip[i].note, clip[i].vel);   /* wrapped to the track's length */
    looper_new_pass(&LOOP);
    char v[24]; snprintf(v, sizeof v, "T%d -> T%d", clip_from + 1, U.track + 1);
    clip_from = -1;
    if (!LOOP.playing) loop_start();
    popup("PASTE TRACK", v);
}

/* ------------------------------------------------------------------ the 16 patterns (project.c, in flash)
 * The current pattern lives in the looper; the others are in flash. Each pattern has a SAVED copy (SHIFT + OCT+ writes
 * it) and, while it has changes that weren't saved, a WORKING copy. The working copy saves by itself: when the loop
 * stops, when another pattern takes over, or after a few seconds untouched while stopped, so nothing is lost over a
 * switch or a power cut. SHIFT + the current pattern's pad reloads the saved copy (UNDO right after takes it back).
 * Saving copies the loop at once and writes it a few words at a time, so playing goes on. Cleanup (erasing, which
 * stalls the CPU for milliseconds) runs only while stopped and untouched. Each pattern keeps its key, scale or style,
 * bars, tempo, MIDI effects and evolving tracks; the setup (track channels, generator, arp) is shared. Every firmware
 * update erases all of it: tools/mpk_patterns.py keeps sets on the computer. */
#define ROOM_KEPT (24u * 1024u)                      /* free flash kept ready for pattern switches while playing */
static uint16_t saved_edits;                         /* LOOP.edits when the pattern was last loaded or written */
static uint32_t saved_meta, saved_setup, saved_glob; /* CRCs of what is stored */
static uint32_t last_input_ms, retry_after;
static uint8_t drop_after;                           /* pattern + 1 whose working copy goes once its SAVE is written */

static pat_meta_t cur_meta(void) { pat_meta_t m; proj_meta_take(&m, U.evolve); return m; }
static void settle_save(void)                        /* a SAVE still being written: finish it, then drop the old changes */
{
    if (!drop_after) return;
    uint8_t p = (uint8_t)(drop_after - 1);
    drop_after = 0;
    if (proj_finish()) proj_pattern_drop(p, PAT_WORK);
}
static uint32_t meta_crc(void) { pat_meta_t m = cur_meta(); return proj_meta_crc(&m); }
static void meta_apply(const pat_meta_t *m) { proj_meta_apply(m); U.evolve = m->evolve; sync_all(); }
static void pattern_clean(void) { saved_edits = LOOP.edits; saved_meta = meta_crc(); }
static bool pattern_dirty(void) { return LOOP.edits != saved_edits || meta_crc() != saved_meta; }
static void setup_clean(void) { saved_setup = proj_setup_crc(U.pattern); }
static void global_clean(void) { saved_glob = proj_global_crc(); }
static bool put_setup(void) { return proj_save_setup(U.pattern) || (proj_make_room(2048) && proj_save_setup(U.pattern)); }
static bool put_global(void) { return proj_save_global() || (proj_make_room(2048) && proj_save_global()); }

uint32_t app_mem_used(void) { return store_used_bytes(); }
uint16_t app_pattern_mask(void) { return proj_pattern_mask(); }
uint8_t app_stutter(void) { return stutter; }
uint32_t app_mem_capacity(void) { return store_capacity_bytes(); }
bool app_saving(void) { return proj_busy(); }
bool app_unsaved(void) { return U.unsaved || pattern_dirty(); }

/* write the loop and the pattern's settings as copy `copy` of pattern `pat`, cleaning up first if needed */
static bool save_loop_as(uint8_t pat, uint8_t copy)
{
    if (backup_restoring()) { notify(NOTIFY_PROBLEM, "Restore running", "wait for it"); return false; }
    pat_meta_t m = cur_meta();
    int r = proj_pattern_save(pat, copy, &LOOP, &m);
    if (r == 0 && proj_make_room(proj_pattern_need(&LOOP))) r = proj_pattern_save(pat, copy, &LOOP, &m);
    if (r <= 0) { notify(NOTIFY_PROBLEM, r == 0 ? "Memory full" : "Save failed", r == 0 ? "not saved" : "flash error"); return false; }
    return true;
}
static bool pattern_persist(void)                    /* changes since the last write: into the working copy */
{
    if (!pattern_dirty() || backup_restoring()) return true;   /* restoring: what is in RAM gets replaced anyway */
    settle_save();                                   /* a SAVE still going: in first, its old changes out, then these */
    looper_new_pass(&LOOP);                          /* recording: close held notes so the saved copy has their offs */
    if (!save_loop_as(U.pattern, PAT_WORK)) return false;
    pattern_clean(); U.unsaved = true;
    return true;
}

static int load_pattern(int pat, uint8_t copy)      /* into the loop and the settings; empty keeps the current sound */
{
    pat_meta_t m;
    int r = proj_pattern_load((uint8_t)pat, copy, &LOOP, &m);
    if (r > 0) {
        uint16_t bpm = S.bpm;
        meta_apply(&m);
        if (S.bpm < 40 || S.bpm > 300) S.bpm = bpm;
    } else sync_all();
    loop_moved();
    return r;
}
static void pattern_apply(int pat)                   /* make `pat` current (stopped, or at the loop boundary) */
{
    if (U.edit_page) edit_close();
    settle_save();
    if (LOOP.recording) looper_record(&LOOP, false);
    for (int i = 0; i < 16; i++) voice_stop(&pv[i]);
    undo_close(); undo_kind = UNDO_NONE; undone = false;   /* undo never reaches into another pattern */
    U.pattern = (uint8_t)(pat & 15); U.pattern_q = -1;
    U.unsaved = proj_pattern_has(U.pattern, PAT_WORK);   /* its unsaved changes, if any, else the saved copy */
    int r = load_pattern(U.pattern, U.unsaved ? PAT_WORK : PAT_SAVED);
    memset(evolve_laps, 0, sizeof evolve_laps);
    pattern_clean();
    if (r < 0) notify(NOTIFY_PROBLEM, "Pattern lost", "it starts empty");
}

static void pattern_save_now(void)                   /* SHIFT + OCT+: this pattern, as it is, becomes the saved one */
{
    char d[20]; snprintf(d, sizeof d, "pattern %d", U.pattern + 1);
    looper_new_pass(&LOOP);
    settle_save();
    if (!proj_finish() || !save_loop_as(U.pattern, PAT_SAVED)) return;   /* written in the background: playing goes on */
    if (proj_pattern_has(U.pattern, PAT_WORK)) drop_after = (uint8_t)(U.pattern + 1);   /* the old changes go once it's in */
    pattern_clean(); U.unsaved = false;
    notify(NOTIFY_SAVED, "Saved", d);
}
static void pattern_reload(void)                     /* SHIFT + the current pattern's pad: back to the saved copy */
{
    char d[20]; snprintf(d, sizeof d, "P%d as saved", U.pattern + 1);
    if (!proj_pattern_has(U.pattern, PAT_SAVED)) { notify(NOTIFY_PROBLEM, "Not saved yet", "save it first"); return; }
    if (!app_unsaved()) { notify(NOTIFY_DONE, "As saved", "nothing to reload"); return; }
    for (int i = 0; i < 16; i++) voice_stop(&pv[i]);
    snap_take();                                     /* UNDO brings the changes back */
    settle_save(); proj_finish();
    proj_pattern_drop(U.pattern, PAT_WORK);
    int r = load_pattern(U.pattern, PAT_SAVED);
    U.unsaved = false;
    pattern_clean();
    if (r < 0) notify(NOTIFY_PROBLEM, "Pattern lost", "it starts empty");
    else notify(NOTIFY_LOADED, "Reloaded", d);
}
static void pattern_duplicate(void)                  /* SHIFT + (+): this pattern into the next one, and go there */
{
    char d[20];
    if (U.pattern >= PATTERNS - 1) { notify(NOTIFY_PROBLEM, "No pattern 17", "P16 is the last"); return; }
    int to = U.pattern + 1;
    looper_new_pass(&LOOP);
    settle_save();
    if (!pattern_persist() || !proj_finish()) return;   /* this one keeps what it has */
    if (!save_loop_as((uint8_t)to, PAT_WORK)) return;   /* the copy: the next one's working copy, written in the background */
    undo_close();
    U.pattern = (uint8_t)to; U.pattern_q = -1; U.unsaved = true;   /* same notes, same sound: nothing jumps */
    pattern_clean();
    snprintf(d, sizeof d, "P%d to P%d", to, to + 1);
    notify(NOTIFY_COPIED, "Duplicated", d);
}

static void pattern_select(int pat)                  /* SHIFT + pad */
{
    char v[24];
    pat &= 15;
    if (pat == U.pattern && U.pattern_q < 0) { pattern_reload(); return; }   /* calling it back: as saved */
    if (pat == U.pattern) { U.pattern_q = -1; snprintf(v, sizeof v, "P%d", pat + 1); popup("PATTERN", v); return; }
    if (LOOP.playing) { U.pattern_q = (int8_t)pat; snprintf(v, sizeof v, "P%d at the loop end", pat + 1); popup("PATTERN", v); return; }
    if (!pattern_persist()) return;
    pattern_apply(pat);
    snprintf(v, sizeof v, "P%d%s", pat + 1, looper_empty(&LOOP) ? " (empty)" : ""); popup("PATTERN", v);
}

static void page_open(uint8_t page)                  /* the track setup page (the only page left) */
{
    U.page = page; U.menu_open = false; U.arp_page = false;
    U.page_sel = U.track;
}
static void set_channel_of(int t, int ch)            /* track setup: any track's channel */
{
    if (t == U.track) { set_track_channel(ch); return; }
    looper_release_channel(&LOOP, (uint8_t)t);       /* its loop notes end on the old channel */
    S.track_ch[t] = (uint8_t)clampi(ch, 0, CH_OFF);
}
static void page_value(int d) { set_channel_of(U.page_sel, S.track_ch[U.page_sel] + d); }   /* - / + */
static void page_turn(int d) { U.page_sel = (uint8_t)clampi(U.page_sel + d, 0, TRACKS - 1); U.bank_b = U.page_sel >= 8; }
static void page_push(void) { U.page = PAGE_NONE; }  /* encoder push: close */

static void storage_boot(void)                       /* power on: the setup, the pattern in use */
{
    proj_init(&FLASH_STORE);
    proj_load_global();
    U.pattern_q = -1;
    uint8_t pat = 0;
    proj_load_setup(&pat);
    pattern_apply(pat);
    setup_clean(); global_clean();
}

static void storage_poll(void)
{
    backup_poll(g_ms);
    if (backup_restoring()) return;                  /* the restore owns the flash until it ends */
    int r = proj_poll(LOOP.playing ? 8 : 64);        /* while playing: small steps, the notes stay on time */
    if (r < 0) { notify(NOTIFY_PROBLEM, "Save failed", "flash error"); saved_edits = (uint16_t)(LOOP.edits - 1); drop_after = 0; U.unsaved = true; }
    if (r > 0 && drop_after) settle_save();          /* a SAVE is in: its old working copy goes */
    static uint32_t t;
    if (g_ms - t < 100) return;
    t = g_ms;
    bool idle = !LOOP.playing && !U.rec_armed && !U.page && !U.menu_open && !proj_busy() && g_ms - last_input_ms > 2500;
    if (!idle || (int32_t)(retry_after - g_ms) > 0) return;
    if (pattern_dirty()) { if (!pattern_persist()) retry_after = g_ms + 10000; return; }
    if (proj_setup_crc(U.pattern) != saved_setup) { if (put_setup()) setup_clean(); else retry_after = g_ms + 10000; return; }
    if (proj_global_crc() != saved_glob) { if (put_global()) global_clean(); else retry_after = g_ms + 10000; return; }
    if (store_free_bytes() < ROOM_KEPT && store_gc_useful()) store_gc_step();   /* one erase at a time */
}

/* ------------------------------------------------------------------ backup of the set over USB (backup.c, tools/mpk_patterns.py) */
const char *app_version(void) { return FW_VERSION; }
uint8_t app_current_pattern(void) { return U.pattern; }
void app_backup_flush(void)                          /* a backup starts: everything in flash first */
{
    settle_save();
    pattern_persist(); proj_finish();
    if (proj_setup_crc(U.pattern) != saved_setup && put_setup()) setup_clean();
    if (proj_global_crc() != saved_glob && put_global()) global_clean();
    popup("BACKUP", "to the computer");
}
void app_backup_begin(void)                          /* a restore starts: stop, keep what was played, show it */
{
    if (LOOP.playing) loop_stop();
    U.rec_armed = false; U.page = PAGE_NONE; U.menu_open = false; U.pattern_q = -1;
    all_notes_off();
    app_backup_flush();
    popup("RESTORE", "from the computer");
    U.pop_until = g_ms + 60000;
}
void app_backup_end(bool ok)                         /* a restore ended: the setup and the pattern again, from flash */
{
    uint8_t pat = 0;
    proj_load_global();
    proj_load_setup(&pat);
    pattern_apply(pat);
    setup_clean(); global_clean();
    char v[24]; snprintf(v, sizeof v, "on pattern %d", U.pattern + 1);
    popup(ok ? "RESTORED" : "RESTORE STOPPED", ok ? v : "it didn't finish");
}

/* ------------------------------------------------------------------ knobs */
static int knob_acc[8];
static bool step_enum(int k, int d, uint8_t *v, int lo, int hi)
{
    knob_acc[k] += d;
    int steps = knob_acc[k] / 4;
    if (!steps) return false;
    knob_acc[k] -= steps * 4;
    int nv = clampi(*v + steps, lo, hi);
    if (nv == *v) return false;
    *v = (uint8_t)nv; return true;
}

static void sound_step(int steps)
{
    int s = clampi(S.sound + steps, 0, sound_count() - 1);
    if (s == S.sound) return;
    for (int i = 0; i < 16; i++) voice_stop(&pv[i]);
    S.sound = (uint8_t)s;
    S.voicing = sound_is_style(s) ? PACKS[s - (SCALE_COUNT - 1)].voicing : SCALE_VOICING[s];   /* the style's preset */
    char t[24]; snprintf(t, sizeof t, "%s - %s", sound_is_style(s) ? "STYLE" : "SCALE", VOICE_NAMES[S.voicing]);
    popup(t, sound_name(s));
    if (sound_is_style(s)) snprintf(U.pop_tag, sizeof U.pop_tag, "%03u", (unsigned)(s - (SCALE_COUNT - 1) + 1) % 1000u);
    sync_all();
}

static const char *const SYNC_NAMES[] = { "Free", "Bar" };
static const char *const ARP_MODE_BRIEF[ARP_MODE_COUNT] = { "Up", "Down", "Up/Dn", "Dn/Up", "Order", "Rand", "Chord", "Conv",
                                                            "Pinky", "Thmb", "Walk", "Bnce", "Incl" };
_Static_assert(ARP_MODE_COUNT == 13, "a short name for every arp mode");
int arp_page_item(int k, const char **name, char *value, int vlen, bool brief)
{
    static const char *const N[8] = { "RATE", "SWING", "MODE", "OCT", "LATCH", "SYNC", "GATE", "BPM" };
    *name = N[k & 7];
    switch (k) {
    case 0: snprintf(value, (size_t)vlen, "%s", ARP_RATE_NAMES[S.arp_rate]); break;
    case 1: snprintf(value, (size_t)vlen, "%d%%", S.arp_swing); break;
    case 2: snprintf(value, (size_t)vlen, "%s", (brief ? ARP_MODE_BRIEF : ARP_MODE_NAMES)[S.arp_mode % ARP_MODE_COUNT]); break;
    case 3: snprintf(value, (size_t)vlen, "%d", S.arp_octaves); break;
    case 4: snprintf(value, (size_t)vlen, "%s", ONOFF[S.arp_latch & 1]); break;
    case 5: snprintf(value, (size_t)vlen, "%s", SYNC_NAMES[U.arp_sync]); break;
    case 6: snprintf(value, (size_t)vlen, "%d%%", S.arp_gate); break;
    default: snprintf(value, (size_t)vlen, "%d", tempo_bpm_display()); break;
    }
    return 8;
}

int gen_page_item(int k, const char **name, char *value, int vlen, bool brief)
{
    static const char *const VOICES_BRIEF[GEN_VOICES_COUNT] = { "C+mel", "Mono", "Poly" };
    static const char *const RHYTHM_BRIEF[GEN_RHYTHM_COUNT] = { "Euclid", "Even", "Sync." };
    static const char *const N[8] = { "VOICE", "LEN", "DENS", "OCT", "BEAT", "MUT", "BARS", "EVO" };   /* short: 8 to a screen */
    const gen_opts_t *g = &S.gen[U.track];
    *name = N[k & 7];
    switch (k) {
    case 0: snprintf(value, (size_t)vlen, "%s", (brief ? VOICES_BRIEF : VOICES_NAMES)[g->voices % GEN_VOICES_COUNT]); break;
    case 1: snprintf(value, (size_t)vlen, "%d%%", g->length); break;
    case 2: snprintf(value, (size_t)vlen, "%d%%", g->density); break;
    case 3: snprintf(value, (size_t)vlen, "%+d", g->reg); break;
    case 4: snprintf(value, (size_t)vlen, "%s", (brief ? RHYTHM_BRIEF : RHYTHM_NAMES)[g->rhythm % GEN_RHYTHM_COUNT]); break;
    case 5: snprintf(value, (size_t)vlen, "%d%%", S.gen_mut[U.track]); break;
    case 6: { static const char *const B[LOOP_LEN_COUNT] = { "1/2", "1", "2", "4", "8", "16" };
              snprintf(value, (size_t)vlen, "%s", B[S.loop_len % LOOP_LEN_COUNT]); } break;
    default: { int n = EVOLVE_LAPS[S.gen_evolve[U.track] & 3];             /* evolves every n loops */
               if (brief) snprintf(value, (size_t)vlen, "%d", n); else snprintf(value, (size_t)vlen, "every %d", n); } break;
    }
    return 8;
}

/* ------------------------------------------------------------------ pattern edit page (SHIFT + EDIT key)
 * Eight settings over every track of the pattern. They work on the notes as they were when the page opened (kept in
 * SNAP, sorted by track, note and time so each note finds its note-off), so a knob turned back undoes its part; leaving
 * the page keeps the result, and UNDO then takes the whole edit back. Pitch leaves tracks on channel 10 (drums) alone. */
typedef struct { int8_t pitch, nudge; uint8_t velo, swing, grid, loose, thin; uint16_t len; } edit_t;
static const edit_t ED_NEUTRAL = { 0, 0, 100, 50, 0, 0, 0, 100 };
static edit_t ED;
static uint32_t ed_seed;
static const uint8_t GRID_UNITS[5] = { 0, 96, 48, 24, 12 };
static const char *const GRID_NAMES[5] = { "Off", "1/4", "1/8", "1/16", "1/32" };
static uint32_t ed_hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
static bool ev_after(const loop_ev_t *a, const loop_ev_t *b)
{
    if (a->ch != b->ch) return a->ch > b->ch;
    if (a->note != b->note) return a->note > b->note;
    return a->pos > b->pos;
}
static void edit_sort(void)                          /* shell sort: SNAP by track, note, time */
{
    static const uint16_t GAPS[] = { 701, 301, 132, 57, 23, 10, 4, 1 };
    for (int g = 0; g < 8; g++)
        for (int i = GAPS[g]; i < SNAP.n; i++) {
            loop_ev_t t = SNAP.ev[i]; int j = i;
            for (; j >= GAPS[g] && ev_after(&SNAP.ev[j - GAPS[g]], &t); j -= GAPS[g]) SNAP.ev[j] = SNAP.ev[j - GAPS[g]];
            SNAP.ev[j] = t;
        }
}
static void edit_build(void)
{
    for (int t = 0; t < TRACKS; t++) looper_release_channel(&LOOP, (uint8_t)t);
    int loose_t = ED.loose * 12 / 100, loose_v = ED.loose / 5;
    LOOP.n = 0; LOOP.hidden = 0;
    for (int g0 = 0, g1; g0 < SNAP.n; g0 = g1) {     /* one group: the same note on the same track */
        for (g1 = g0; g1 < SNAP.n && SNAP.ev[g1].ch == SNAP.ev[g0].ch && SNAP.ev[g1].note == SNAP.ev[g0].note; g1++) {}
        int L = looper_len_of(&LOOP, SNAP.ev[g0].ch & 15);   /* the track's own round */
        for (int k = g0; k < g1; k++) {
            const loop_ev_t *e = &SNAP.ev[k];
            if (!e->vel || !looper_ev_visible(e)) continue;
            int len = LOOP_PPQN / 4, off = -1;       /* its note-off: the next one of the group, round the loop */
            for (int j = 1; j < g1 - g0; j++) {
                const loop_ev_t *f = &SNAP.ev[g0 + (k - g0 + j) % (g1 - g0)];
                if (!f->vel) { off = f->pos; len = (f->pos - e->pos + L) % L; if (!len) len = L; break; }
            }
            if (e->pos >= L) {                       /* past the track's end (it was longer): kept as it was */
                if (off > e->pos && LOOP.n + 2 <= LOOP_MAX_EVENTS) { LOOP.ev[LOOP.n++] = *e; LOOP.ev[LOOP.n] = *e; LOOP.ev[LOOP.n].pos = (uint16_t)off; LOOP.ev[LOOP.n++].vel = 0; }
                continue;
            }
            uint32_t h = ed_hash(ed_seed ^ (uint32_t)k);
            if (ED.thin && h % 100 < ED.thin) continue;
            int pos = e->pos;
            if (ED.grid) { int g = GRID_UNITS[ED.grid]; pos = (pos + g / 2) / g * g; }
            if (ED.swing > 50 && ((pos + 12) / 24) & 1) pos += (ED.swing - 50) * 48 / 100;   /* the off-beat 16ths, later */
            if (loose_t) pos += (int)((h >> 8) % (uint32_t)(2 * loose_t + 1)) - loose_t;
            pos = ((pos + ED.nudge * LOOP_PPQN / 16) % L + L) % L;   /* nudge: 1/64 notes */
            len = len * ED.len / 100; len = len < 1 ? 1 : len > L - 1 ? L - 1 : len;
            uint8_t tr = e->ch & 15;
            int note = S.track_ch[tr] == 9 ? e->note : clampi(e->note + ED.pitch, 0, 127);
            int v = e->vel * ED.velo / 100;
            if (loose_v) v += (int)((h >> 20) % (uint32_t)(2 * loose_v + 1)) - loose_v;
            if (LOOP.n + 2 > LOOP_MAX_EVENTS) break;
            LOOP.ev[LOOP.n++] = (loop_ev_t){ (uint16_t)pos, (uint8_t)note, (uint8_t)clampi(v, 1, 127), tr, e->layer };
            LOOP.ev[LOOP.n++] = (loop_ev_t){ (uint16_t)((pos + len) % L), (uint8_t)note, 0, tr, e->layer };
        }
    }
    LOOP.edits++;
}
static void edit_open(void)
{
    if (LOOP.recording) looper_record(&LOOP, false);
    snap_take(); edit_sort();
    ED = ED_NEUTRAL; ed_seed = g_ms * 2654435761u;
    U.edit_page = true; U.arp_page = false; U.last_knob = -1;
}
static void edit_close(void)
{
    U.edit_page = false;
    if (memcmp(&ED, &ED_NEUTRAL, sizeof ED)) notify(NOTIFY_DONE, "Pattern edited", "UNDO takes it back");
    ED = ED_NEUTRAL;
}
static void edit_knob(int k, int d)
{
    U.last_knob = (int8_t)k;
    switch (k) {
    case 0: ED.pitch = (int8_t)clampi(ED.pitch + d, -12, 12); break;
    case 1: ED.velo = (uint8_t)clampi(ED.velo + d * 5, 25, 200); break;
    case 2: ED.len = (uint16_t)clampi(ED.len + d * 5, 25, 400); break;
    case 3: ED.swing = (uint8_t)clampi(ED.swing + d, 50, 75); break;
    case 4: step_enum(k, d, &ED.grid, 0, 4); break;
    case 5: ED.loose = (uint8_t)clampi(ED.loose + d * 5, 0, 100); break;
    case 6: ED.thin = (uint8_t)clampi(ED.thin + d * 5, 0, 90); break;
    default: ED.nudge = (int8_t)clampi(ED.nudge + d, -16, 16); break;
    }
    edit_build();
}
int edit_page_item(int k, const char **name, char *value, int vlen, bool brief)
{
    static const char *const N[8] = { "PITCH", "VELO", "LEN", "SWING", "GRID", "LOOSE", "THIN", "NUDGE" };
    (void)brief;
    *name = N[k & 7];
    switch (k) {
    case 0: snprintf(value, (size_t)vlen, ED.pitch ? "%+d" : "0", ED.pitch); break;
    case 1: snprintf(value, (size_t)vlen, "%d%%", ED.velo); break;
    case 2: snprintf(value, (size_t)vlen, "%d%%", ED.len); break;
    case 3: snprintf(value, (size_t)vlen, "%d%%", ED.swing); break;
    case 4: snprintf(value, (size_t)vlen, "%s", GRID_NAMES[ED.grid % 5]); break;
    case 5: snprintf(value, (size_t)vlen, "%d%%", ED.loose); break;
    case 6: snprintf(value, (size_t)vlen, "%d%%", ED.thin); break;
    default: snprintf(value, (size_t)vlen, ED.nudge ? "%+d/64" : "0", ED.nudge); break;
    }
    return 8;
}

static void set_loop_len(uint8_t i)
{
    S.loop_len = i;
    looper_set_length(&LOOP, LOOP_LENS[S.loop_len % LOOP_LEN_COUNT]);
    loop_moved();
}

static void knob(int k, int d)
{
    char v[24];
    if (U.page == PAGE_SETUP) {                      /* track setup: K1-K8 = channel of T1-T8 (BANK B: T9-T16) */
        int t = k + (U.bank_b ? 8 : 0);
        uint8_t ch = S.track_ch[t];
        if (step_enum(k, d, &ch, 0, CH_OFF)) set_channel_of(t, ch);
        U.page_sel = (uint8_t)t;
        return;
    }
    if (U.edit_page) { edit_knob(k, d); return; }
    if (U.gen_hold) {                                /* holding (+): this track's generator settings */
        gen_opts_t *g = &S.gen[U.track];
        uint8_t b;
        U.gen_used = true; U.last_knob = (int8_t)k;
        switch (k) {
        case 0: step_enum(k, d, &g->voices, 0, GEN_VOICES_COUNT - 1); break;
        case 1: g->length = (uint8_t)clampi(g->length + d * 5, 0, 100); break;
        case 2: g->density = (uint8_t)clampi(g->density + d * 5, 0, 100); break;
        case 3: b = (uint8_t)(g->reg + 2); if (step_enum(k, d, &b, 0, 4)) g->reg = (int8_t)(b - 2); break;
        case 4: step_enum(k, d, &g->rhythm, 0, GEN_RHYTHM_COUNT - 1); break;
        case 5: S.gen_mut[U.track] = (uint8_t)clampi(S.gen_mut[U.track] + d * 5, 5, 60); break;
        case 6: b = S.loop_len; if (step_enum(k, d, &b, 0, LOOP_LEN_COUNT - 1)) set_loop_len(b); break;
        case 7: step_enum(k, d, &S.gen_evolve[U.track], 0, 3); break;
        }
        return;
    }
    if (U.arp_page) {                                /* the printed arp labels */
        uint8_t b;
        U.last_knob = (int8_t)k;
        switch (k) {
        case 0: step_enum(k, d, &S.arp_rate, 0, ARP_RATE_COUNT - 1); break;
        case 1: S.arp_swing = (uint8_t)clampi(S.arp_swing + d, 50, 75); break;
        case 2: step_enum(k, d, &S.arp_mode, 0, ARP_MODE_COUNT - 1); break;
        case 3: step_enum(k, d, &S.arp_octaves, 1, 4); break;
        case 4: b = S.arp_latch; if (step_enum(k, d, &b, 0, 1)) { S.arp_latch = b; if (!b) arp_clear(&ARP); } break;
        case 5: b = U.arp_sync; if (step_enum(k, d, &b, 0, 1)) U.arp_sync = b; break;
        case 6: S.arp_gate = (uint8_t)clampi(S.arp_gate + d, 5, 100); break;
        case 7: S.bpm = (uint16_t)clampi(S.bpm + d, 40, 300); break;
        }
        sync_all();
        return;
    }
    if (U.shift) {                                   /* SHIFT layer: MIDI effects, each with its picture */
        switch (k) {
        case 0: step_enum(k, d, &S.fx_drift, 0, 7); popup_fx(FXV_DRIFT, 0); break;
        case 1: { uint8_t sh = (uint8_t)(S.fx_shift + 7); step_enum(k, d, &sh, 0, 14); S.fx_shift = (int8_t)(sh - 7);
                  popup_fx(FXV_SHIFT, 1); } break;
        case 2: step_enum(k, d, &S.fx_echo, 0, 7); popup_fx(FXV_ECHO, 2); break;
        case 3: S.fx_strum = (uint8_t)clampi(S.fx_strum + d, 0, 60); popup_fx(FXV_STRUM, 3); break;
        case 4: step_enum(k, d, &S.fx_gate, 0, GATE_PATTERNS - 1); popup_fx(FXV_GATE, 4); break;
        case 5: step_enum(k, d, &S.fx_ratchet, 0, 4); popup_fx(FXV_RATCHET, 5); break;
        case 6: {                                    /* the current track's own bars (stutter: on the mod wheel) */
            uint8_t b = S.track_len[U.track];
            if (step_enum(k, d, &b, 0, LOOP_LEN_COUNT)) { S.track_len[U.track] = b; sync_all(); loop_moved(); }
            popup_track("TRACK BARS", b ? LOOP_LEN_NAMES[b - 1] : "As pattern");
            return; }
        case 7: step_enum(k, d, &S.fx_speed, 0, 2); popup_fx(FXV_SPEED, 7); break;
        }
        sync_all();
        return;
    }
    switch (k) {                                     /* main page */
    case 0: if (step_enum(k, d, &S.root, 0, 11)) { for (int i = 0; i < 16; i++) voice_stop(&pv[i]); popup("KEY", NOTE_NAMES[S.root]); } break;
    case 1: knob_acc[1] += d; { int st = knob_acc[1] / 4; if (st) { knob_acc[1] -= st * 4; sound_step(st); } } return;
    case 2: if (step_enum(k, d, &S.voicing, 0, VOICE_COUNT - 1)) { for (int i = 0; i < 16; i++) voice_stop(&pv[i]); popup("VOICING", VOICE_NAMES[S.voicing]); } break;
    case 3: step_enum(k, d, &S.fx_octaver, 0, OCT_COUNT - 1); popup_fx(FXV_OCTAVER, 3); break;
    case 4: { uint8_t ch = cur_ch(); if (step_enum(k, d, &ch, 0, CH_OFF)) set_track_channel(ch);
              else { popup("TRACK CHANNEL", ""); U.pop_kind = POP_TRACK; } } break;
    case 5: step_enum(k, d, &S.fx_harmony, 0, HARM_COUNT - 1); popup_fx(FXV_HARMONY, 5); break;
    case 6: { uint8_t b = S.loop_len; if (step_enum(k, d, &b, 0, LOOP_LEN_COUNT - 1)) { set_loop_len(b); popup("BARS", LOOP_LEN_NAMES[S.loop_len]); } } return;
    case 7: S.bpm = (uint16_t)clampi(S.bpm + d, 40, 300); snprintf(v, sizeof v, "%d BPM", S.bpm); popup("TEMPO", v); break;
    }
    sync_all();
}

/* ------------------------------------------------------------------ mod wheel: CC 1, one MIDI effect, or nothing
 * SHIFT + wheel picks (the list rolls with the wheel, bottom = plain CC 1, top = off); let go of SHIFT and the wheel
 * plays only that effect, from its lowest setting at the bottom to its highest at the top. Strum makes the wheel a pick
 * (above). Power on: plain CC 1. */
static int fx_steps(int fx)
{
    switch (fx) {
    case FXV_STRUM: return 61;            case FXV_OCTAVER: return OCT_COUNT;  case FXV_ECHO: return 8;
    case FXV_RATCHET: return 5;           case FXV_GATE: return GATE_PATTERNS; case FXV_DRIFT: return 8;
    case FXV_SHIFT: return 15;            case FXV_HARMONY: return HARM_COUNT; case FXV_STUTTER: return 5;
    case FXV_BLOOM: return FX_BLOOM_MAX + 1;
    default: return 3;                                                        /* speed */
    }
}
/* The note effects on the wheel act on one track: the one it was last moved on. They stand in, on that track only,
 * for the pattern's setting (the knobs'); the wheel's own setting is not saved. Stutter and speed move the loop's
 * clock, so they stay for the whole pattern. */
static uint8_t *fx_field(int fx)
{
    switch (fx) {
    case FXV_OCTAVER: return &S.fx_octaver; case FXV_ECHO: return &S.fx_echo;  case FXV_RATCHET: return &S.fx_ratchet;
    case FXV_GATE: return &S.fx_gate;       case FXV_DRIFT: return &S.fx_drift; case FXV_SHIFT: return (uint8_t *)&S.fx_shift;
    case FXV_HARMONY: return &S.fx_harmony; case FXV_BLOOM: return &S.fx_bloom; default: return NULL;
    }
}
static const uint8_t FXW_OF[FXV_COUNT] = { [FXV_OCTAVER] = FXW_OCTAVER, [FXV_ECHO] = FXW_ECHO, [FXV_RATCHET] = FXW_RATCHET,
    [FXV_GATE] = FXW_GATE, [FXV_DRIFT] = FXW_DRIFT, [FXV_SHIFT] = FXW_SHIFT, [FXV_HARMONY] = FXW_HARMONY, [FXV_BLOOM] = FXW_BLOOM };
static uint8_t wheel_val;                            /* the wheel's setting of its effect, as the byte in S */
void app_wheel_swap(void)                            /* the screen draws the wheel's setting: swap it in, then back */
{
    uint8_t *f = fx_field(U.wheel_fx);
    if (f) { uint8_t t = *f; *f = wheel_val; wheel_val = t; }
}
static void wheel_free(void) { FX.wheel_track = FX_NO_TRACK; FX.wheel_fx = FXW_NONE; wheel_val = 0; }
static void wheel_move(uint8_t v)
{
    uint8_t was = U.wheel_pos;
    U.wheel_pos = v;
    if (U.shift) {                                   /* picking: nothing is sent */
        int sel = v * FXV_COUNT / 128;
        U.wheel_pick = true; U.wheel_fx = (uint8_t)(sel < FXV_COUNT ? sel : FXV_COUNT - 1);
        return;
    }
    if (U.wheel_fx == FXV_OFF) return;
    if (U.wheel_fx == FXV_MOD) { if (cur_ch() < 16) midi3((uint8_t)(0xB0 | cur_ch()), 1, v); popup_fx(FXV_MOD, -1); return; }
    if (U.wheel_fx == FXV_STRUM) { pick(was, v); popup_fx(FXV_STRUM, -1); return; }
    int i = v * fx_steps(U.wheel_fx) / 128;
    if (fx_field(U.wheel_fx)) {                      /* on this track only */
        wheel_val = (uint8_t)(U.wheel_fx == FXV_SHIFT ? i - 7 : i);
        FX.wheel_track = U.track; FX.wheel_fx = FXW_OF[U.wheel_fx]; FX.wheel_val = (int8_t)wheel_val;
    } else if (U.wheel_fx == FXV_STUTTER) stutter_set((uint8_t)i);
    else if (S.fx_speed != i) { S.fx_speed = (uint8_t)i; sync_all(); }
    popup_fx(U.wheel_fx, -1);
}

/* ------------------------------------------------------------------ menu (encoder push): turn = setting, - / + = value */
typedef struct { const char *name; uint8_t *p; uint8_t lo, hi; const char *const *labels; } menu_t;
static const menu_t MENU[] = {
    { "Keys",         &S.keymap,       0, KEYMAP_COUNT - 1, KEYMAP_NAMES },
    { "Chord type",   &S.scale_chords, 0, F_COUNT - 1, FLAVOUR_NAMES },
    { "Velocity",     &S.vel_curve,    0, VEL_CURVE_COUNT - 1, VEL_NAMES },
    { "Arp accent",   &S.arp_accent,   0, 1, ONOFF },
    { "Repeat rate",  &S.repeat_rate,  0, ARP_RATE_COUNT - 1, ARP_RATE_NAMES },
    { "Clock",        &S.clock_src,    0, CLK_SRC_COUNT - 1, CLK_NAMES },
    { "MIDI clock out", &S.clock_out,  0, 1, ONOFF },
    { "Clock in jack",  &S.clk_in,     0, 1, ONOFF },
    { "Clock in rate",  &S.clk_in_ppqn, 0, 3, PPQN_NAMES },
    { "Clock out jack", &S.clk_jack_out, 0, 1, ONOFF },
    { "Clock out rate", &S.clk_out_ppqn, 0, 3, PPQN_NAMES },
    { "DIN out",      &S.din_out,      0, 1, ONOFF },
};
int menu_count(void) { return (int)(sizeof MENU / sizeof MENU[0]) + 2; }   /* + the pad octave, track setup */
#define MENU_PAD_OCT (menu_count() - 2)
#define MENU_SETUP   (menu_count() - 1)
void menu_item(int i, const char **name, char *value, int vlen)
{
    if (i == MENU_SETUP) { *name = "Track setup"; snprintf(value, (size_t)vlen, "- + opens"); return; }
    if (i == MENU_PAD_OCT) { *name = "Pad octave"; snprintf(value, (size_t)vlen, "%+d", S.pad_octave); return; }
    const menu_t *m = &MENU[i]; *name = m->name;
    if (m->labels) snprintf(value, (size_t)vlen, "%s", m->labels[*m->p]);
    else snprintf(value, (size_t)vlen, "%d", *m->p);
}
static void menu_adjust(int sel, int d)
{
    if (sel == MENU_SETUP) { page_open(PAGE_SETUP); return; }
    all_notes_off();
    if (sel == MENU_PAD_OCT) S.pad_octave = (int8_t)clampi(S.pad_octave + d, -3, 3);
    else { const menu_t *m = &MENU[sel]; *m->p = (uint8_t)clampi(*m->p + d, m->lo, m->hi); }
    sync_all();
}

/* ------------------------------------------------------------------ buttons */
static void button(int b, bool down)
{
    char v[24];
    if (b == BTN_SHIFT) {                            /* SHIFT leaves a page; let go after picking: what the wheel plays */
        U.shift = down;
        if (down && U.page) U.page = PAGE_NONE;
        if (!down && U.wheel_pick) { U.wheel_pick = false; if (!pick_mode()) unfret(); wheel_free(); popup_fx(U.wheel_fx, -1); }
        return;
    }
    if (b == BTN_OVERDUB && !down) {                 /* (+) released: a tap generates, a hold only set things */
        if (U.gen_hold) { U.gen_hold = false; if (!U.gen_used) do_generate(); }
        return;
    }
    if (!down) return;
    if (U.menu_open) {                               /* menu: - / + change the value, push or SHIFT closes */
        if (b == BTN_MINUS || b == BTN_PLUS) { menu_adjust(U.menu_sel, b == BTN_PLUS ? 1 : -1); return; }
        if (b == BTN_ENC) { U.menu_open = false; return; }
    }
    if (U.page) {                                    /* SAVE / LOAD / SETUP: - + value, push = do it; BANK flips T1-8 / T9-16 */
        if (b == BTN_MINUS || b == BTN_PLUS) { page_value(b == BTN_PLUS ? 1 : -1); return; }
        if (b == BTN_ENC) { page_push(); return; }
        if (b != BTN_BANK) U.page = PAGE_NONE;       /* any other button leaves the page and does its own job */
    }
    if (U.arp_page && b != BTN_ARP && b != BTN_LATCH) U.arp_page = false;   /* any other button leaves the arp page */
    if (U.edit_page) edit_close();                   /* and the edit page (UNDO then takes the edit back) */
    switch (b) {
    case BTN_OCT_DOWN: case BTN_OCT_UP:
        if (U.shift) { if (b == BTN_OCT_DOWN) page_open(PAGE_SETUP); else pattern_save_now(); return; }   /* OCT+: SAVE */
        if (button_held(BTN_OCT_DOWN) && button_held(BTN_OCT_UP)) {   /* both: reset + panic */
            all_notes_off(); fx_panic(); S.octave = 0; S.pad_octave = 0; midi_panic(0xFFFF);
            popup("PANIC", "octaves reset");
            break;
        }
        S.octave = (int8_t)clampi(S.octave + (b == BTN_OCT_UP ? 1 : -1), -3, 3);
        snprintf(v, sizeof v, "%+d", S.octave); popup("OCTAVE", v);
        break;
    case BTN_ARP:
        if (U.shift) { U.arp_page = !U.arp_page; U.last_knob = -1; break; }
        S.arp_on ^= 1; all_notes_off(); popup("ARP", ONOFF[S.arp_on]);
        break;
    case BTN_LATCH:
        if (U.shift) { S.full_level ^= 1; popup("FULL LEVEL", ONOFF[S.full_level]); break; }
        S.arp_latch ^= 1; if (!S.arp_latch) arp_clear(&ARP); popup("ARP LATCH", ONOFF[S.arp_latch]);
        break;
    case BTN_NOTE_REPEAT:
        if (U.shift) { S.repeat_rate = (uint8_t)((S.repeat_rate + 1) % ARP_RATE_COUNT); popup("REPEAT RATE", ARP_RATE_NAMES[S.repeat_rate]); break; }
        S.note_repeat ^= 1; snprintf(v, sizeof v, "%s %s", ONOFF[S.note_repeat], ARP_RATE_NAMES[S.repeat_rate]); popup("NOTE REPEAT", v);
        break;
    case BTN_TAP:
        if (U.shift) { S.metronome ^= 1; popup("METRONOME", S.metronome ? "On (channel 10)" : "Off"); break; }
        tempo_tap();
        break;
    case BTN_BANK:
        U.bank_b = !U.bank_b; popup("BANK", U.bank_b ? "B: chords 9-16" : "A: chords 1-8");
        break;
    case BTN_MINUS: case BTN_PLUS:
        if (U.shift) { if (b == BTN_PLUS) pattern_duplicate(); return; }   /* SHIFT + (+): duplicate to the next pattern */
        set_track(U.track + (b == BTN_PLUS ? 1 : -1));
        break;
    case BTN_ENC:
        U.menu_open = true;
        break;
    case BTN_PLUGIN:
        if (U.shift) { do_copy_paste(); return; }    /* SHIFT + PLUGIN: copy a track, then paste it on another */
        break;
    case BTN_UNDO:
        if (U.shift) do_redo(); else do_undo();
        break;
    case BTN_LOOP:                                   /* clear: the current track, SHIFT = the whole pattern */
        if (U.shift) do_clear_pattern(); else do_clear_track();
        break;
    case BTN_PLAY:
        if (U.shift) {                               /* CONTINUE: from where it stopped */
            if (!LOOP.playing) { U.rec_armed = false; loop_start_at(cue_acc, cue_hold); popup("LOOPER", "Continue"); }
            break;
        }
        if (LOOP.playing) { loop_stop(); popup("LOOPER", "Stop"); }
        else { U.rec_armed = false; loop_start(); popup("LOOPER", looper_empty(&LOOP) ? "Play (empty)" : "Play"); }
        break;
    case BTN_RECORD:
        if (U.shift) { popup("QUANTIZE", "coming later"); break; }
        if (!LOOP.playing) { U.rec_armed = !U.rec_armed; popup("RECORD", U.rec_armed ? "Armed: play!" : "Disarmed"); break; }
        looper_record(&LOOP, !LOOP.recording);
        popup_track("RECORD", LOOP.recording ? "Overdub" : "Rec off");
        break;
    case BTN_OVERDUB:                                /* (+): tap = generate (on release), SHIFT = mutate, hold = settings */
        if (U.shift) { do_mutate(false); break; }
        U.gen_hold = true; U.gen_used = false; U.gen_since = g_ms; U.last_knob = -1;
        return;
    }
    sync_all();
}

/* ------------------------------------------------------------------ events */
void app_event(const input_ev_t *e)
{
    if (e->type != EV_PAD_PRESSURE) last_input_ms = g_ms;   /* autosave waits until nothing is touched */
    switch (e->type) {                               /* anything else touched closes the undo window */
    case EV_KEY_ON: undo_close(); break;
    case EV_PAD_ON: if (!U.gen_hold && !U.shift) undo_close(); break;
    case EV_KNOB:   if (!U.gen_hold || e->a == 6) undo_close(); break;
    case EV_BTN_DOWN: if (e->a != BTN_SHIFT && e->a != BTN_UNDO && e->a != BTN_OVERDUB) undo_close(); break;
    default: break;
    }
    switch (e->type) {
    case EV_KEY_ON:  key_on(e->a, e->b); break;
    case EV_KEY_OFF: key_off(e->a); break;
    case EV_PAD_ON:  pad_on(e->a + (U.bank_b ? 8 : 0), e->b); break;
    case EV_PAD_OFF: voice_stop(&pv[e->a]); voice_stop(&pv[e->a + 8]);
                     if (fret_pad >= 0 && (fret_pad & 7) == e->a) unfret();   /* the fret let go: the strings stop */
                     break;
    case EV_PAD_PRESSURE: if (cur_ch() < 16 && !S.arp_on) midi3((uint8_t)(0xD0 | cur_ch()), e->b, 0); break;
    case EV_KNOB: knob(e->a, e->d); break;
    case EV_ENC:
        if (U.page) page_turn(e->d);
        else if (U.menu_open) U.menu_sel = (uint8_t)clampi(U.menu_sel + e->d, 0, menu_count() - 1);
        else sound_step(e->d);
        break;
    case EV_PITCH:
        if (cur_ch() < 16) {
            midi3((uint8_t)(0xE0 | cur_ch()), (uint8_t)((e->d + 8192) & 0x7F), (uint8_t)((e->d + 8192) >> 7));
            if (e->d) bent |= (uint16_t)(1u << cur_ch()); else bent &= (uint16_t)~(1u << cur_ch());
        }
        break;
    case EV_MOD:   wheel_move(e->b); break;
    case EV_PEDAL: pedal_down = e->b; if (cur_ch() < 16) midi3((uint8_t)(0xB0 | cur_ch()), 64, e->b ? 127 : 0); break;
    case EV_BTN_DOWN: button(e->a, true); break;
    case EV_BTN_UP:   button(e->a, false); break;
    case EV_BTN_LONG: break;
    }
}

void app_midi_in(const uint8_t p[4])
{
    switch (p[1]) {
    case 0xF8: tempo_midi_clock(); break;
    case 0xFA: case 0xFB:                            /* Start / Continue */
        if (p[1] == 0xFA) { tempo_ext_start(); arp_reset_phase(&ARP); cue_acc = 0; cue_hold = true; }
        if (LOOP.playing) loop_seek(cue_acc, cue_hold);
        else if (U.loop_resume) { U.loop_resume = false; loop_start_at(cue_acc, cue_hold); }
        break;
    case 0xFC:                                       /* Stop: pause the loop, resume on the next Start */
        if (LOOP.playing) { loop_stop(); U.loop_resume = true; }
        break;
    case 0xF2: {                                     /* Song Position Pointer (in 16ths) */
        uint16_t spp = (uint16_t)(p[2] | (p[3] << 7));
        tempo_song_position(spp);
        cue_acc = (int32_t)spp * 6 * (int32_t)loop_step(); cue_hold = true;
        if (LOOP.playing && tempo_external()) loop_seek(cue_acc, true);
        break; }
    default: break;
    }
}

/* ------------------------------------------------------------------ LEDs */
static void leds(void)
{
    /* Chord pads in warm tones, heat rising with the pull: tonic = the screen's orange (home), subdominant = yellow
     * (moving away), dominant = red (wants to resolve). Held = HOT, at rest = DIM: a table of its own, since a
     * plain division of 0..32 levels turns orange into red. Levels to tune on the unit. */
    static const uint8_t HOT[3][3] = { { 32, 11, 0 }, { 28, 24, 0 }, { 32, 2, 0 } };
    static const uint8_t DIM_FN[3][3] = { { 6, 2, 0 }, { 5, 4, 0 }, { 6, 0, 0 } };
    if (U.shift && !U.gen_hold) {                    /* SHIFT: the patterns in orange. current bright, stored dim, queued blinking */
        uint16_t stored = proj_pattern_mask();
        for (int p = 0; p < 8; p++) {
            int pat = p + (U.bank_b ? 8 : 0);
            bool on = pat == U.pattern_q ? ((g_ms / 100) & 1) : pat == U.pattern;
            if (on) pad_rgb(p, 32, 11, 0);
            else if (pat != U.pattern_q && (stored >> pat & 1)) pad_rgb(p, 4, 1, 0);
            else pad_rgb(p, 0, 0, 0);
        }
    } else
    for (int p = 0; p < 8; p++) {
        int pad = p + (U.bank_b ? 8 : 0);
        const uint8_t *h = pv[pad].held ? HOT[pad_fn[pad]] : DIM_FN[pad_fn[pad]];
        pad_rgb(p, h[0], h[1], h[2]);
    }
    const uint8_t DIM = 3;
    led_set(BTN_LEDS[BTN_ARP][0], S.arp_on ? LED_MAX : DIM);
    led_set(BTN_LEDS[BTN_LATCH][0], S.full_level ? (((g_ms / 400) & 1) ? LED_MAX : 8) : S.arp_latch ? LED_MAX : DIM);
    led_set(BTN_LEDS[BTN_NOTE_REPEAT][0], S.note_repeat ? LED_MAX : DIM);
    uint32_t tc = tempo_tick_count();
    led_set(BTN_LEDS[BTN_TAP][0], (tc % 24) < 4 ? LED_MAX : DIM);                     /* beat */
    led_set(BTN_LEDS[BTN_OCT_DOWN][0], S.octave < 0 ? LED_MAX : DIM);
    led_set(BTN_LEDS[BTN_OCT_UP][0], S.octave > 0 ? LED_MAX : DIM);
    led_set(BTN_LEDS[BTN_BANK][0], U.bank_b ? 0 : 12);
    led_set(BTN_LEDS[BTN_BANK][1], U.bank_b ? 12 : 0);
    led_set(LED_SHIFT, U.shift ? LED_MAX : DIM);
    led_set(BTN_LEDS[BTN_MINUS][0], DIM);
    led_set(BTN_LEDS[BTN_PLUS][0], DIM);
    bool beat = (tc % 24) < 4;
    led_set(BTN_LEDS[BTN_RECORD][0], LOOP.recording ? (beat ? LED_MAX : 10) : U.rec_armed ? (((g_ms / 120) & 1) ? LED_MAX : 0) : DIM);
    led_set(BTN_LEDS[BTN_PLAY][0], LOOP.playing ? (beat ? LED_MAX : 12) : DIM);
    led_set(BTN_LEDS[BTN_UNDO][0], (undo_kind && !undone) || LOOP.n ? 8 : DIM);
    led_set(LED_LOOP, track_has_notes(U.track) ? (LOOP.playing && LOOP.pos < 24 ? LED_MAX : 10) : DIM);
    led_set(BTN_LEDS[BTN_OVERDUB][0], U.gen_hold ? LED_MAX : (U.evolve >> U.track & 1) ? (((g_ms / 400) & 1) ? LED_MAX : 6) : DIM);
    led_set(BTN_LEDS[BTN_PLUGIN][0], 0); led_set(BTN_LEDS[BTN_PLUGIN][1], 1);
}

/* ------------------------------------------------------------------ main-loop work */
void app_init(void)
{
    settings_defaults();
    arp_init(&ARP, arp_out, NULL);
    ARP.theory = &T;
    fx_init(&FX);
    looper_init(&LOOP, loop_out, NULL);
    looper_init(&SNAP, loop_out, NULL);
    looper_set_length(&LOOP, LOOP_LENS[S.loop_len % LOOP_LEN_COUNT]);
    storage_boot();                                  /* the setup and the pattern in use (sync_all inside) */
    backup_init(midi_sysex);
    U.last_knob = -1; U.wheel_fx = FXV_MOD;
}

void app_poll(void)
{
    static uint8_t repeat_tick;
    uint32_t cts;
    while (te1_pop(&cts)) if (S.clk_in) tempo_clockin_pulse(cts);   /* the clock-in jack leads the tempo */
    int ticks = tempo_poll();
    for (int i = 0; i < ticks; i++) {
        uint32_t tc = tempo_tick_count();
        ARP.tick_ms = tempo_ms_per_tick();
        if (loop_hold) loop_hold = false; else loop_acc += (int32_t)loop_step();
        loop_acc_ms = g_ms;
        if (tc % 6 == 0) fx_step16((uint8_t)((tc / 6) & 15), g_ms);
        if (S.metronome && (LOOP.playing || U.rec_armed)) {   /* click on channel 10: high on the bar, low on beats */
            if (tc % 24 == 0) midi3(0x99, tc % 96 == 0 ? 76 : 77, tc % 96 == 0 ? 120 : 80);
            if (tc % 24 == 3) { midi3(0x89, 76, 0); midi3(0x89, 77, 0); }
        }
        loop_update();
        if (U.arp_sync && tc % 96 == 0) arp_reset_phase(&ARP);
        if (S.arp_on) arp_tick(&ARP, g_ms);
        if (S.note_repeat && ++repeat_tick >= ARP_RATE_TICKS[S.repeat_rate]) {   /* held pads strike again */
            repeat_tick = 0;
            for (int p = 0; p < 16; p++) if (pv[p].held && !pv[p].to_arp) {
                fx_group_begin();
                for (int n = 0; n < pv[p].n; n++) { live_note(pv[p].ch, pv[p].notes[n], 0); live_note(pv[p].ch, pv[p].notes[n], pv[p].vel); }
                fx_group_end(g_ms);
            }
        }
        if (S.clock_out && (!tempo_external() || tempo_clockin())) midi1(0xF8);
        if (S.clk_jack_out && tc % PPQN_DIV[S.clk_out_ppqn & 3] == 0) te1_pulse(5);
    }
    loop_update();
    arp_poll(&ARP, g_ms);
    FX.echo_ms = tempo_ms_per_tick() * 18;           /* dotted 1/8 */
    FX.ratchet_ms = tempo_ms_per_tick() * 3;         /* 1/32 */
    fx_poll(g_ms);
    storage_poll();
    static uint32_t led_t;
    if (g_ms - led_t >= 20) { led_t = g_ms; leds(); }
}
