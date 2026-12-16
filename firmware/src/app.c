/* MPK mini IV DoggedUp: the play layer (build 0.10). Ported from OPENMPK3's app.c with the IV mapping (.codex/MAPPING.md
 * draft 9): keys (chromatic by default, or the scale), 16 chord pads (BANK B = colour versions of chords 1-8), 16 tracks
 * each on its own MIDI channel, arp, note repeat, tempo, MIDI effects. Looper, generator and patterns come next. */
#include "app.h"
#include "board.h"
#include "settings.h"
#include "tempo.h"
#include "packs.h"
#include "fx.h"
#include "midi.h"
#include <stdio.h>
#include <string.h>

ui_state_t U;
theory_cfg_t T;
uint8_t g_scale, g_pack;
arp_t ARP;

static const char *const ONOFF[] = { "Off", "On" };
static const char *const VEL_NAMES[] = { "Soft", "Linear", "Hard", "Fixed" };
static const char *const KEYMAP_NAMES[] = { "In scale", "White keys", "Chromatic" };
static const char *const CLK_NAMES[] = { "Auto", "Internal" };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void popup(const char *title, const char *value)
{
    snprintf(U.pop_title, sizeof U.pop_title, "%s", title);
    snprintf(U.pop_value, sizeof U.pop_value, "%s", value);
    U.pop_tag[0] = 0;
    U.pop_until = g_ms + 1200;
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

static uint8_t live_from = FXS_LIVE;
static void live_note(uint8_t ch, uint8_t n, uint8_t v)
{
    if (ch >= 16) return;
    fx_note(ch, n, v, g_ms, live_from);
}
static void arp_out(uint8_t n, uint8_t v, bool on, void *ctx)
{
    (void)ctx; live_from = FXS_ARP; live_note(cur_ch(), n, on ? (v ? v : 1) : 0); live_from = FXS_LIVE;
}

/* ------------------------------------------------------------------ voices: remember exactly what each key/pad sent */
typedef struct { uint8_t notes[8], n, ch, vel; bool to_arp, held; } voice_t;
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
bool app_pad_held(void) { for (int i = 0; i < 16; i++) if (pv[i].held) return true; return false; }
static void all_notes_off(void)
{
    for (int i = 0; i < 25; i++) voice_stop(&kv[i]);
    for (int i = 0; i < 16; i++) voice_stop(&pv[i]);
    arp_clear(&ARP);
}

/* Leaving a channel (another track, or this track's channel changed): what is held releases where it started (voices
 * remember), the arp restarts, pitch bend and mod go back to rest on the old channel, and sustain moves along. */
static bool pedal_down;
static void leave_channel(uint8_t old, uint8_t now)
{
    if (old == now) return;
    arp_clear(&ARP);
    if (old < 16) {
        midi3((uint8_t)(0xE0 | old), 0x00, 0x40);
        midi3((uint8_t)(0xB0 | old), 1, 0);
        if (pedal_down) midi3((uint8_t)(0xB0 | old), 64, 0);
    }
    if (pedal_down && now < 16) midi3((uint8_t)(0xB0 | now), 64, 127);
}
static void ch_text(char *b, int n, uint8_t ch) { if (ch < 16) snprintf(b, (size_t)n, "CH %d", ch + 1); else snprintf(b, (size_t)n, "OFF"); }
static void set_track(int t)
{
    t = (t + TRACKS) % TRACKS;
    leave_channel(cur_ch(), S.track_ch[t]);
    U.track = (uint8_t)t;
    char v[24], c[8]; ch_text(c, sizeof c, cur_ch());
    snprintf(v, sizeof v, "T%d  %s", t + 1, c);
    popup("TRACK", v);
}
static void set_track_channel(int ch)
{
    uint8_t old = cur_ch();
    S.track_ch[U.track] = (uint8_t)clampi(ch, 0, CH_OFF);
    leave_channel(old, cur_ch());
    char v[24], c[8]; ch_text(c, sizeof c, cur_ch());
    snprintf(v, sizeof v, "T%d  %s", U.track + 1, c);
    popup("TRACK CHANNEL", v);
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
    FX.ratchet = S.fx_ratchet; FX.gate = S.fx_gate; FX.harmony = S.fx_harmony; FX.thin = 0; FX.accent = 0; FX.euclid = 0;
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
    else if (key < 24) popup(key == 20 ? "COPY PATTERN" : key == 21 ? "COPY TRACK" : key == 22 ? "MUTATE ALL" : "PRINT FX",
                             "with the looper");
    else { S.clock_src = (uint8_t)((S.clock_src + 1) % CLK_SRC_COUNT); popup("CLOCK SOURCE", CLK_NAMES[S.clock_src]); }
    sync_all();
}

static void key_on(int key, uint8_t vel)
{
    if (U.shift) { key_shift(key); return; }
    uint8_t note = (uint8_t)(T.keymap == KEYMAP_SPREAD ? spread_key_note(&T, key, S.octave) : map_key_note(&T, key_note(key)));
    voice_stop(&kv[key]);
    voice_start(&kv[key], &note, 1, cur_ch(), curve(vel), S.arp_on);
    U.last_note = note; U.note_until = g_ms + 900;
}
static void key_off(int key) { voice_stop(&kv[key]); }

static void pad_on(int pad, uint8_t vel)
{
    if (U.shift) { char v[24]; snprintf(v, sizeof v, "P%d: with storage", pad + 1); popup("PATTERN", v); return; }
    uint8_t notes[8]; char name[16];
    int n = pad_notes(pad, notes, name);
    if (S.full_level) vel = 127;
    voice_stop(&pv[pad]);
    voice_start(&pv[pad], notes, n, cur_ch(), curve(vel), S.arp_on);
    snprintf(U.chord_name, sizeof U.chord_name, "%s", name);
    U.chord_fn = pad_fn[pad];
    U.chord_until = g_ms + 1500;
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
int arp_page_item(int k, const char **name, char *value, int vlen)
{
    static const char *const N[8] = { "DIVISION", "SWING", "MODE", "OCT", "LATCH", "SYNC", "GATE", "BPM" };
    *name = N[k & 7];
    switch (k) {
    case 0: snprintf(value, (size_t)vlen, "%s", ARP_RATE_NAMES[S.arp_rate]); break;
    case 1: snprintf(value, (size_t)vlen, "%d%%", S.arp_swing); break;
    case 2: snprintf(value, (size_t)vlen, "%s", ARP_MODE_NAMES[S.arp_mode]); break;
    case 3: snprintf(value, (size_t)vlen, "%d", S.arp_octaves); break;
    case 4: snprintf(value, (size_t)vlen, "%s", ONOFF[S.arp_latch & 1]); break;
    case 5: snprintf(value, (size_t)vlen, "%s", SYNC_NAMES[U.arp_sync]); break;
    case 6: snprintf(value, (size_t)vlen, "%d%%", S.arp_gate); break;
    default: snprintf(value, (size_t)vlen, "%d", tempo_bpm_display()); break;
    }
    return 8;
}

static void knob(int k, int d)
{
    char v[24];
    if (U.arp_page) {                                /* the printed arp labels */
        uint8_t b;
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
    if (U.shift) {                                   /* SHIFT layer: MIDI effects */
        switch (k) {
        case 0: step_enum(k, d, &S.fx_drift, 0, 7);
                if (S.fx_drift) snprintf(v, sizeof v, "+/-%d steps", S.fx_drift); else snprintf(v, sizeof v, "Off");
                popup("PITCH DRIFT", v); break;
        case 1: { uint8_t sh = (uint8_t)(S.fx_shift + 7); step_enum(k, d, &sh, 0, 14); S.fx_shift = (int8_t)(sh - 7);
                  if (S.fx_shift) snprintf(v, sizeof v, "%+d steps", S.fx_shift); else snprintf(v, sizeof v, "Off");
                  popup("SCALE SHIFT", v); } break;
        case 2: step_enum(k, d, &S.fx_echo, 0, 7);
                if (S.fx_echo) snprintf(v, sizeof v, "%d repeats", S.fx_echo); else snprintf(v, sizeof v, "Off");
                popup("SPIRAL ECHO", v); break;
        case 3: S.fx_strum = (uint8_t)clampi(S.fx_strum + d, 0, 60);
                if (S.fx_strum) snprintf(v, sizeof v, "%d ms", S.fx_strum); else snprintf(v, sizeof v, "Off");
                popup("STRUM", v); break;
        case 4: step_enum(k, d, &S.fx_gate, 0, GATE_PATTERNS - 1); popup("TRANCE GATE", GATE_NAMES[S.fx_gate]); break;
        case 5: step_enum(k, d, &S.fx_ratchet, 0, 4);
                if (S.fx_ratchet) snprintf(v, sizeof v, "x%d", S.fx_ratchet + 1); else snprintf(v, sizeof v, "Off");
                popup("RATCHET", v); break;
        case 6: popup("STUTTER", "with the looper"); break;
        case 7: popup("LOOP SPEED", "with the looper"); break;
        }
        sync_all();
        return;
    }
    switch (k) {                                     /* main page */
    case 0: if (step_enum(k, d, &S.root, 0, 11)) { for (int i = 0; i < 16; i++) voice_stop(&pv[i]); popup("KEY", NOTE_NAMES[S.root]); } break;
    case 1: knob_acc[1] += d; { int st = knob_acc[1] / 4; if (st) { knob_acc[1] -= st * 4; sound_step(st); } } return;
    case 2: if (step_enum(k, d, &S.voicing, 0, VOICE_COUNT - 1)) { for (int i = 0; i < 16; i++) voice_stop(&pv[i]); popup("VOICING", VOICE_NAMES[S.voicing]); } break;
    case 3: step_enum(k, d, &S.fx_octaver, 0, OCT_COUNT - 1); popup("OCTAVER", OCTAVER_NAMES[S.fx_octaver]); break;
    case 4: { uint8_t ch = cur_ch(); if (step_enum(k, d, &ch, 0, CH_OFF)) set_track_channel(ch);
              else { char c[8]; ch_text(c, sizeof c, cur_ch()); snprintf(v, sizeof v, "T%d  %s", U.track + 1, c); popup("TRACK CHANNEL", v); } } break;
    case 5: step_enum(k, d, &S.fx_harmony, 0, HARM_COUNT - 1); popup("SHADOW HARMONY", HARMONY_NAMES[S.fx_harmony]); break;
    case 6: popup("BARS", "with the looper"); break;
    case 7: S.bpm = (uint16_t)clampi(S.bpm + d, 40, 300); snprintf(v, sizeof v, "%d BPM", S.bpm); popup("TEMPO", v); break;
    }
    sync_all();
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
    { "DIN out",      &S.din_out,      0, 1, ONOFF },
};
int menu_count(void) { return (int)(sizeof MENU / sizeof MENU[0]) + 1; }   /* + the pad octave */
void menu_item(int i, const char **name, char *value, int vlen)
{
    if (i == menu_count() - 1) { *name = "Pad octave"; snprintf(value, (size_t)vlen, "%+d", S.pad_octave); return; }
    const menu_t *m = &MENU[i]; *name = m->name;
    if (m->labels) snprintf(value, (size_t)vlen, "%s", m->labels[*m->p]);
    else snprintf(value, (size_t)vlen, "%d", *m->p);
}
static void menu_adjust(int sel, int d)
{
    all_notes_off();
    if (sel == menu_count() - 1) S.pad_octave = (int8_t)clampi(S.pad_octave + d, -3, 3);
    else { const menu_t *m = &MENU[sel]; *m->p = (uint8_t)clampi(*m->p + d, m->lo, m->hi); }
    sync_all();
}

/* ------------------------------------------------------------------ buttons */
static void button(int b, bool down)
{
    char v[24];
    if (b == BTN_SHIFT) { U.shift = down; return; }
    if (!down) return;
    if (U.menu_open) {                               /* menu: - / + change the value, push or SHIFT closes */
        if (b == BTN_MINUS || b == BTN_PLUS) { menu_adjust(U.menu_sel, b == BTN_PLUS ? 1 : -1); return; }
        if (b == BTN_ENC) { U.menu_open = false; return; }
    }
    if (U.arp_page && b != BTN_ARP && b != BTN_LATCH) U.arp_page = false;   /* any other button leaves the arp page */
    switch (b) {
    case BTN_OCT_DOWN: case BTN_OCT_UP:
        if (U.shift) { popup(b == BTN_OCT_UP ? "SAVE" : "PROJECT SETUP", "with storage"); break; }
        if (button_held(BTN_OCT_DOWN) && button_held(BTN_OCT_UP)) {   /* both: reset + panic */
            all_notes_off(); fx_panic(); S.octave = 0; S.pad_octave = 0; midi_panic(0xFFFF);
            popup("PANIC", "octaves reset");
            break;
        }
        S.octave = (int8_t)clampi(S.octave + (b == BTN_OCT_UP ? 1 : -1), -3, 3);
        snprintf(v, sizeof v, "%+d", S.octave); popup("OCTAVE", v);
        break;
    case BTN_ARP:
        if (U.shift) { U.arp_page = !U.arp_page; break; }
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
        if (U.shift) { popup("METRONOME", "with the looper"); break; }
        tempo_tap();
        break;
    case BTN_BANK:
        U.bank_b = !U.bank_b; popup("BANK", U.bank_b ? "B: chords 9-16" : "A: chords 1-8");
        break;
    case BTN_MINUS: case BTN_PLUS:
        set_track(U.track + (b == BTN_PLUS ? 1 : -1));
        break;
    case BTN_ENC:
        U.menu_open = true;
        break;
    case BTN_PLUGIN:
        if (U.shift) popup("LOAD", "with storage");
        break;
    case BTN_UNDO: case BTN_LOOP: case BTN_PLAY: case BTN_RECORD: case BTN_OVERDUB:
        popup(b == BTN_OVERDUB ? "GENERATE" : "LOOPER", "next build");
        break;
    }
    sync_all();
}

/* ------------------------------------------------------------------ events */
void app_event(const input_ev_t *e)
{
    switch (e->type) {
    case EV_KEY_ON:  key_on(e->a, e->b); break;
    case EV_KEY_OFF: key_off(e->a); break;
    case EV_PAD_ON:  pad_on(e->a + (U.bank_b ? 8 : 0), e->b); break;
    case EV_PAD_OFF: voice_stop(&pv[e->a]); voice_stop(&pv[e->a + 8]); break;
    case EV_PAD_PRESSURE: if (cur_ch() < 16 && !S.arp_on) midi3((uint8_t)(0xD0 | cur_ch()), e->b, 0); break;
    case EV_KNOB: knob(e->a, e->d); break;
    case EV_ENC:
        if (U.menu_open) U.menu_sel = (uint8_t)clampi(U.menu_sel + e->d, 0, menu_count() - 1);
        else sound_step(e->d);
        break;
    case EV_PITCH: if (cur_ch() < 16) midi3((uint8_t)(0xE0 | cur_ch()), (uint8_t)((e->d + 8192) & 0x7F), (uint8_t)((e->d + 8192) >> 7)); break;
    case EV_MOD:   if (cur_ch() < 16) midi3((uint8_t)(0xB0 | cur_ch()), 1, e->b); break;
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
    case 0xFA: tempo_ext_start(); arp_reset_phase(&ARP); break;
    case 0xF2: tempo_song_position((uint16_t)(p[2] | (p[3] << 7))); break;
    default: break;
    }
}

/* ------------------------------------------------------------------ LEDs */
static void leds(void)
{
    static const uint8_t HUE[3][3] = { { 0, 10, 32 }, { 4, 32, 6 }, { 32, 12, 0 } };   /* tonic, subdominant, dominant */
    for (int p = 0; p < 8; p++) {
        int pad = p + (U.bank_b ? 8 : 0);
        const uint8_t *h = HUE[pad_fn[pad]];
        int div = pv[pad].held ? 1 : 6;
        pad_rgb(p, (uint8_t)(h[0] / div), (uint8_t)(h[1] / div), (uint8_t)(h[2] / div));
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
    for (int b = BTN_UNDO; b <= BTN_OVERDUB; b++) if (b != BTN_ENC && BTN_LEDS[b][0] != NO_LED) led_set(BTN_LEDS[b][0], 1);
    led_set(BTN_LEDS[BTN_PLUGIN][0], 0); led_set(BTN_LEDS[BTN_PLUGIN][1], 1);
}

/* ------------------------------------------------------------------ main-loop work */
void app_init(void)
{
    settings_defaults();
    arp_init(&ARP, arp_out, NULL);
    ARP.theory = &T;
    fx_init(&FX);
    sync_all();
}

void app_poll(void)
{
    static uint8_t repeat_tick;
    int ticks = tempo_poll();
    for (int i = 0; i < ticks; i++) {
        uint32_t tc = tempo_tick_count();
        ARP.tick_ms = tempo_ms_per_tick();
        if (tc % 6 == 0) fx_step16((uint8_t)((tc / 6) & 15), g_ms);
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
        if (S.clock_out && !tempo_external()) midi1(0xF8);
    }
    arp_poll(&ARP, g_ms);
    FX.echo_ms = tempo_ms_per_tick() * 18;           /* dotted 1/8 */
    FX.ratchet_ms = tempo_ms_per_tick() * 3;         /* 1/32 */
    fx_poll(g_ms);
    static uint32_t led_t;
    if (g_ms - led_t >= 20) { led_t = g_ms; leds(); }
}
