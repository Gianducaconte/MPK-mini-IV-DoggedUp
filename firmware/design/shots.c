/* MPK mini IV DoggedUp: draws the keyboard's screen (src/ui.c, the firmware's own drawing code) on the computer.
 * Each scene sets the state the keyboard would be in and writes the 160 x 80 frame as a PPM into the folder given;
 * design/sheet.py turns them into enlarged PNGs and one contact sheet. `make -C firmware shots`. */
#include "app.h"
#include "board.h"
#include "settings.h"
#include "packs.h"
#include "fx.h"
#include <stdio.h>
#include <string.h>

/* ---- what the firmware's other modules would provide */
ui_state_t U; theory_cfg_t T; arp_t ARP; looper_t LOOP; uint8_t g_scale, g_pack;
uint16_t lcd_fb[LCD_H][LCD_W];
volatile uint32_t g_ms = 1000, g_ticks;
static uint32_t ticks; static uint16_t bpm = 120, sounding; static bool playing_ext, clockin, pad_held;
static uint16_t pmask; static uint8_t stut;
uint32_t tempo_tick_count(void) { return ticks; }
uint16_t tempo_bpm_display(void) { return bpm; }
bool tempo_external(void) { return playing_ext; }
bool tempo_clockin(void) { return clockin; }
uint16_t shot_sounding(void) { return sounding; }   /* src/ui.c is built with fx_sounding renamed to this */
bool usb_mounted(void) { return true; }
bool app_pad_held(void) { return pad_held; }
bool app_saving(void) { return false; }
uint16_t app_pattern_mask(void) { return pmask; }
uint8_t app_stutter(void) { return stut; }
static bool unsaved_shot;
bool app_unsaved(void) { return unsaved_shot; }
uint32_t app_mem_used(void) { return 28470; }
uint32_t app_mem_capacity(void) { return 83968; }
bool app_track_has_notes(int t)
{
    for (int i = 0; i < LOOP.n; i++) if (LOOP.ev[i].ch == t) return true;
    return false;
}
int  sound_count(void) { return (SCALE_COUNT - 1) + PACK_COUNT; }
bool sound_is_style(int s) { return s >= SCALE_COUNT - 1; }
const char *sound_name(int s) { return sound_is_style(s) ? PACKS[s - (SCALE_COUNT - 1)].name : SCALES[s].name; }
static int find_sound(const char *n) { for (int s = 0; s < sound_count(); s++) if (!strcmp(sound_name(s), n)) return s; return 0; }

int gen_page_item(int k, const char **name, char *v, int n, bool brief)
{
    static const char *const N[8] = { "VOICE", "LEN", "DENS", "OCT", "BEAT", "MUT", "BARS", "EVO" };   /* as app.c */
    static const char *const V[8] = { "Chords+mel", "60%", "35%", "+1", "Straight", "15%", "2", "every 4" };
    static const char *const B[8] = { "C+mel", "60%", "35%", "+1", "Even", "15%", "2", "4" };
    *name = N[k]; snprintf(v, (size_t)n, "%s", (brief ? B : V)[k]); return 8;
}
int arp_page_item(int k, const char **name, char *v, int n, bool brief)
{
    static const char *const N[8] = { "RATE", "SWING", "MODE", "OCT", "LATCH", "SYNC", "GATE", "BPM" };
    static const char *const V[8] = { "1/16T", "57%", "Up/Dn Incl", "2", "On", "Bar", "60%", "122" };
    static const char *const B[8] = { "1/16T", "57%", "Incl", "2", "On", "Bar", "60%", "122" };
    *name = N[k]; snprintf(v, (size_t)n, "%s", (brief ? B : V)[k]); return 8;
}
int menu_count(void) { return 14; }
void menu_item(int i, const char **name, char *v, int n)
{
    static const char *const N[14] = { "Keys", "Chord type", "Velocity", "Arp accent", "Repeat rate", "Clock",
        "MIDI clock out", "Clock in jack", "Clock in rate", "Clock out jack", "Clock out rate", "DIN out", "Pad octave", "Project setup" };
    static const char *const V[14] = { "Chromatic", "Triads", "Linear", "Off", "1/16", "Auto", "On", "On", "4 PPQN", "On",
        "4 PPQN", "On", "+0", "- + opens" };
    *name = N[i % 14]; snprintf(v, (size_t)n, "%s", V[i % 14]);
}

/* ---- a loop with something on several tracks */
static void ev(uint16_t pos, uint8_t t, uint8_t note, uint16_t len)
{
    LOOP.ev[LOOP.n++] = (loop_ev_t){ (uint16_t)(pos % LOOP.length), note, 100, t, 1 };
    LOOP.ev[LOOP.n++] = (loop_ev_t){ (uint16_t)((pos + len) % LOOP.length), note, 0, t, 1 };
}
static void song(void)
{
    memset(&LOOP, 0, sizeof LOOP);
    LOOP.length = 2 * LOOP_BAR; LOOP.layer = 1; LOOP.edits++;
    for (int b = 0; b < 32; b++) { if (b % 4 == 0) ev((uint16_t)(b * 24), 0, 36, 10); if (b % 4 == 2) ev((uint16_t)(b * 24), 0, 38, 10); }   /* drums */
    for (int b = 0; b < 32; b++) ev((uint16_t)(b * 24 + 12), 1, 42, 6);                                    /* hats */
    static const uint8_t BASS[8] = { 33, 33, 40, 38, 36, 36, 31, 33 };
    for (int i = 0; i < 8; i++) ev((uint16_t)(i * 96), 2, BASS[i], 70);                                    /* bass */
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) ev((uint16_t)(i * 192), 4, (uint8_t)(57 + k * 4), 180);   /* chords */
    static const uint16_t MEL[10] = { 0, 72, 96, 168, 240, 288, 384, 456, 552, 648 };
    for (int i = 0; i < 10; i++) ev(MEL[i], 6, (uint8_t)(69 + i % 5), 40);                                 /* melody */
    for (int i = 0; i < 6; i++) ev((uint16_t)(400 + i * 48), 9, 81, 20);                                   /* a counter line */
    LOOP.playing = true; LOOP.pos = 300;
}

static void base(void)
{
    memset(&U, 0, sizeof U);
    settings_defaults();
    U.pop_knob = -1; U.last_knob = -1; U.pattern_q = -1; U.pattern = 2; U.track = 4;
    S.root = 9; S.sound = (uint8_t)find_sound("Neo Soul 1");
    ticks = 30; bpm = 122; sounding = 0; pad_held = false; pmask = 0x0027; stut = 0; playing_ext = clockin = false; unsaved_shot = false;
    song();
    U.wheel_pos = 0; U.wheel_fx = FXV_MOD;
}
static void popup(uint8_t kind, int knob, const char *title, const char *value)
{
    U.pop_kind = kind; U.pop_knob = (int8_t)knob;
    snprintf(U.pop_title, sizeof U.pop_title, "%s", title); snprintf(U.pop_value, sizeof U.pop_value, "%s", value);
    U.pop_until = g_ms + 1000;
}
static void fxpop(int fx, int knob, bool shift) { popup(POP_FX, knob, "", ""); U.pop_fx = (uint8_t)fx; U.shift = shift; }

static void notify(uint8_t kind, const char *title, const char *detail)
{
    U.notify_kind = kind; snprintf(U.notify_title, sizeof U.notify_title, "%s", title); snprintf(U.notify_detail, sizeof U.notify_detail, "%s", detail);
    U.notify_since = g_ms - 500; U.notify_until = g_ms + 800;
}
static const char *dir;
static void save(const char *name)                   /* the frame as it is */
{
    char path[512]; snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", LCD_W, LCD_H);
    for (int y = 0; y < LCD_H; y++) for (int x = 0; x < LCD_W; x++) {
        uint16_t v = lcd_fb[y][x]; v = (uint16_t)(v >> 8 | v << 8);        /* undo the panel's byte order */
        uint8_t rgb[3] = { (uint8_t)((v >> 11) << 3), (uint8_t)(((v >> 5) & 63) << 2), (uint8_t)((v & 31) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static void shot(const char *name) { ui_draw(); save(name); }

int main(int argc, char **argv)
{
    dir = argc > 1 ? argv[1] : ".";
    base(); shot("01-home-playing");
    base(); S.root = 2; S.sound = (uint8_t)find_sound("Dorian"); LOOP.playing = false; U.track = 0; shot("02-home-stopped");
    base(); S.sound = (uint8_t)find_sound("Bali Gamelan"); LOOP.recording = true; shot("03-home-recording");
    base(); LOOP.length = 8 * LOOP_BAR; LOOP.pos = 1700; LOOP.recording = true; S.sound = (uint8_t)find_sound("Minor"); S.root = 0; shot("03b-home-8bars-rec");
    base(); U.pattern_q = 6; clockin = true; bpm = 96; shot("03c-home-queued-clock");
    base(); popup(POP_KNOB, 7, "TEMPO", "128 BPM"); shot("04-knob-tempo");
    base(); popup(POP_KNOB, 4, "TRACK 5 CHANNEL", "9"); shot("05-knob-channel");
    base(); popup(POP_KNOB, 1, "STYLE 042", "Neo Soul 1"); shot("05b-knob-style");
    base(); U.track = 9; popup(POP_TRACK, -1, "", ""); shot("06-track");
    base(); pad_held = true; snprintf(U.chord_name, sizeof U.chord_name, "Am7"); sounding = (1 << 9) | (1 << 0) | (1 << 4) | (1 << 7); shot("07-chord");
    base(); S.fx_strum = 30; fxpop(FXV_STRUM, 3, true); shot("08-fx-strum");
    base(); S.fx_gate = 4; fxpop(FXV_GATE, 4, true); shot("09-fx-gate");
    base(); S.fx_echo = 4; fxpop(FXV_ECHO, 2, true); shot("10-fx-echo");
    base(); S.fx_octaver = OCT_BOTH; fxpop(FXV_OCTAVER, 3, false); U.shift = false; shot("11-fx-octaver");
    base(); S.fx_ratchet = 3; fxpop(FXV_RATCHET, 5, true); shot("12-fx-ratchet");
    base(); S.fx_drift = 3; fxpop(FXV_DRIFT, 0, true); shot("13-fx-drift");
    base(); S.fx_harmony = HARM_3RD; fxpop(FXV_HARMONY, 5, false); U.shift = false; shot("14-fx-harmony");
    base(); stut = 2; fxpop(FXV_STUTTER, 6, true); shot("15-fx-stutter");
    base(); S.fx_strum = 45; U.wheel_pos = 64; fxpop(FXV_STRUM, -1, false); shot("16-wheel-strum");
    base(); U.wheel_pick = true; U.shift = true; U.wheel_pos = 30; S.fx_octaver = OCT_UP1; shot("17-picker");
    base(); U.wheel_pick = true; U.shift = true; U.wheel_pos = 63; S.fx_gate = 4; shot("18-picker-2");
    base(); U.shift = true; U.pattern_q = 5; shot("19-patterns");
    base(); U.menu_open = true; U.menu_sel = 8; shot("20-menu");
    base(); U.gen_hold = true; U.gen_used = true; U.last_knob = 2; shot("21-generator");
    base(); U.arp_page = true; S.arp_on = 1; U.last_knob = 0; shot("22-arp");
    base(); S.fx_speed = 2; fxpop(FXV_SPEED, 7, true); shot("26-fx-speed");
    base(); S.fx_shift = 2; fxpop(FXV_SHIFT, 1, true); shot("27-fx-shift");
    base(); notify(NOTIFY_CLEARED, "Track 16 cleared", "UNDO to restore"); shot("30-note-clear-track");
    base(); notify(NOTIFY_CLEARED, "Pattern cleared", "UNDO to restore"); shot("31-note-clear-pattern");
    base(); notify(NOTIFY_SAVED, "Saved", "pattern 3"); shot("32-note-saved");
    base(); notify(NOTIFY_LOADED, "Reloaded", "P3 as saved"); shot("33-note-loaded");
    base(); notify(NOTIFY_COPIED, "Duplicated", "P3 to P4"); shot("33b-note-duplicated");
    base(); notify(NOTIFY_PROBLEM, "Not saved yet", "save it first"); shot("33c-note-not-saved");
    base(); notify(NOTIFY_SAVED, "Backed up", "to the computer"); shot("34-note-backup");
    base(); notify(NOTIFY_UNDO, "Undo", "last part"); shot("35-note-undo");
    base(); notify(NOTIFY_REDO, "Redo", "back again"); shot("36-note-redo");
    base(); notify(NOTIFY_NEW, "New part", "on track 5"); shot("37-note-new");
    base(); notify(NOTIFY_PROBLEM, "Memory full", "not saved"); shot("38-note-problem");
    base(); unsaved_shot = true; shot("01b-home-unsaved");
    base(); U.pattern_view = true; shot("40-pattern-view");
    base(); U.pattern_view = true; LOOP.recording = true; U.track = 9; LOOP.length = 4 * LOOP_BAR; LOOP.edits++; shot("41-pattern-view-rec");
    base(); U.gen_hold = true; U.gen_used = true; U.last_knob = 0; shot("21b-generator-voice");
    base(); U.arp_page = true; S.arp_on = 1; U.last_knob = 2; shot("22b-arp-mode");
    base(); U.arp_page = true; S.arp_on = 1; U.last_knob = 3; shot("22c-arp-mode-other");
    base(); snprintf(U.pop_title, sizeof U.pop_title, "EDIT PAGE"); snprintf(U.pop_value, sizeof U.pop_value, "Coming later");
            U.pop_kind = POP_TEXT; U.pop_until = g_ms + 1000; shot("43-edit-later");
    ui_splash("build 0.16", false); save("00-splash");
    base(); U.page = PAGE_SETUP; U.page_sel = 2; S.track_ch[2] = 9; S.track_ch[5] = CH_OFF; shot("25-setup");
    return 0;
}
