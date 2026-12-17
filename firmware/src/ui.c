/* MPK mini IV DoggedUp: the 160 x 80 colour screen. Main view (track, sound, key), chord and note views while
 * playing, popups for every change, the menu, the arp page, and the SAVE / LOAD / project setup pages. */
#include "app.h"
#include "board.h"
#include "gfx.h"
#include "settings.h"
#include "tempo.h"
#include "packs.h"
#include "fx.h"
#include "usb.h"
#include "project.h"
#include <stdio.h>
#include <string.h>

#define BG     RGB(0, 0, 0)
#define BAR    RGB(18, 40, 80)
#define WHITE  RGB(255, 255, 255)
#define GREY   RGB(140, 140, 140)
#define DIM    RGB(80, 80, 80)
#define ORANGE RGB(255, 150, 0)
#define CYAN   RGB(40, 190, 255)
static const uint16_t FN_COL[3] = { RGB(40, 120, 255), RGB(60, 220, 90), RGB(255, 130, 20) };   /* tonic, sub, dominant */

static int fit_scale(const char *s, int w, int maxs) { for (int sc = maxs; sc > 1; sc--) if (gfx_text_width(s, sc) <= w) return sc; return 1; }

/* top bar: pattern, track and channel left (P3>5 = pattern 5 comes at the loop end), tempo right (c = clock jack,
 * e = MIDI clock), arp mark */
static void top_bar(void)
{
    char b[24];
    gfx_fill(0, 0, LCD_W, 13, BAR);
    uint8_t ch = S.track_ch[U.track];
    if (U.pattern_q >= 0) snprintf(b, sizeof b, "P%d>%d T%d", U.pattern + 1, U.pattern_q + 1, U.track + 1);
    else if (ch < 16) snprintf(b, sizeof b, "P%d T%d CH%d", U.pattern + 1, U.track + 1, ch + 1);
    else snprintf(b, sizeof b, "P%d T%d OFF", U.pattern + 1, U.track + 1);
    gfx_text(3, 3, b, 1, U.pattern_q >= 0 && ((g_ms / 250) & 1) ? ORANGE : WHITE);
    bool beat = (tempo_tick_count() % 24) < 4;
    snprintf(b, sizeof b, "%d%s", tempo_bpm_display(), tempo_clockin() ? "c" : tempo_external() ? "e" : "");
    int w = gfx_text_width(b, 1);
    gfx_text(LCD_W - w - 3, 3, b, 1, beat ? ORANGE : WHITE);
    const char *st = U.rec_armed ? "ARM" : LOOP.recording ? "REC" : LOOP.playing ? "PLAY" : NULL;
    int x = LCD_W - w - 8;
    if (st) {
        uint16_t c = LOOP.recording || U.rec_armed ? RGB(230, 40, 40) : RGB(40, 170, 70);
        int sw = gfx_text_width(st, 1) + 4;
        x -= sw;
        if (!(U.rec_armed && ((g_ms / 150) & 1))) gfx_fill(x, 1, sw, 11, c);
        gfx_text(x + 2, 3, st, 1, WHITE);
        x -= 4;
    }
    if (S.arp_on) gfx_text(x - 18, 3, "ARP", 1, CYAN);
    if (LOOP.playing) gfx_fill(0, 12, (int)((uint32_t)LOOP.pos * LCD_W / LOOP.length), 1, ORANGE);   /* loop progress */
    if (!usb_mounted()) gfx_fill(LCD_W - 2, 0, 2, 13, RGB(255, 60, 60));          /* no USB host: red edge */
}

/* bottom line: what is switched on */
static void bottom_line(void)
{
    char b[40] = "";
    size_t l = 0;
    if (S.octave)     l += (size_t)snprintf(b + l, sizeof b - l, "OCT%+d ", S.octave);
    if (S.pad_octave) l += (size_t)snprintf(b + l, sizeof b - l, "PAD%+d ", S.pad_octave);
    if (S.arp_on)     l += (size_t)snprintf(b + l, sizeof b - l, "%s %s ", ARP_RATE_NAMES[S.arp_rate], ARP_MODE_NAMES[S.arp_mode]);
    if (S.note_repeat) l += (size_t)snprintf(b + l, sizeof b - l, "RPT ");
    if (S.full_level) l += (size_t)snprintf(b + l, sizeof b - l, "FULL ");
    l += (size_t)snprintf(b + l, sizeof b - l, "%c", U.bank_b ? 'B' : 'A');
    gfx_text(3, LCD_H - 9, b, 1, GREY);
    char r[12];                                      /* right: the project, or SAVING while a pattern is written */
    if (app_saving()) snprintf(r, sizeof r, "SAVING"); else snprintf(r, sizeof r, "PRJ %02d", U.project);
    gfx_text(LCD_W - gfx_text_width(r, 1) - 3, LCD_H - 9, r, 1, app_saving() ? ORANGE : GREY);
}

static void kb_text(char *b, int n, uint32_t bytes) { snprintf(b, (size_t)n, "%u.%u KB", (unsigned)(bytes / 1024), (unsigned)(bytes % 1024 * 10 / 1024)); }

/* SAVE / LOAD: project number big, what it holds, the memory in use */
static void project_page_draw(void)
{
    bool save = U.page == PAGE_SAVE;
    char b[28];
    gfx_fill(0, 0, LCD_W, 13, save ? RGB(130, 50, 10) : RGB(20, 90, 50));
    gfx_text(3, 3, save ? "SAVE PROJECT" : "LOAD PROJECT", 1, WHITE);
    uint32_t used = app_mem_used(), cap = app_mem_capacity(); if (!cap) cap = 1;
    snprintf(b, sizeof b, "MEM %u%%", (unsigned)(used * 100 / cap));
    gfx_text(LCD_W - gfx_text_width(b, 1) - 3, 3, b, 1, WHITE);
    snprintf(b, sizeof b, "%02d", U.page_sel);
    int x = gfx_text(6, 20, b, 3, ORANGE) + 10;
    uint32_t pb = app_project_bytes(U.page_sel);
    bool cur = U.page_sel == U.project;
    gfx_text(x, 20, cur ? "this project" : pb ? "saved" : "empty", 1, cur ? CYAN : pb ? WHITE : GREY);
    if (pb) { kb_text(b, sizeof b, pb); gfx_text(x, 31, b, 1, GREY); }
    if (save && !cur && pb) gfx_text(x, 42, "gets replaced", 1, ORANGE);
    if (!save && !cur && !pb) gfx_text(x, 42, "starts new", 1, GREY);
    gfx_fill(3, 56, LCD_W - 6, 4, RGB(40, 40, 40));
    gfx_fill(3, 56, (int)((uint32_t)(LCD_W - 6) * (used > cap ? cap : used) / cap), 4, used > cap * 9 / 10 ? RGB(255, 60, 60) : CYAN);
    gfx_text(3, LCD_H - 9, save ? "turn: number  push: save" : "turn: number  push: load", 1, GREY);
}

/* PROJECT SETUP: the MIDI channel of 8 tracks (BANK B: T9-T16), the chosen one in orange */
static void setup_page_draw(void)
{
    char b[28];
    int base = U.bank_b ? 8 : 0;
    gfx_fill(0, 0, LCD_W, 13, RGB(70, 30, 90));
    snprintf(b, sizeof b, "SETUP PRJ %02d  T%d-%d", U.project, base + 1, base + 8);
    gfx_text(3, 3, b, 1, WHITE);
    for (int k = 0; k < 8; k++) {
        int t = base + k, x = (k & 3) * 40 + 2, y = k < 4 ? 17 : 43;
        uint8_t ch = S.track_ch[t];
        char n[8], v[8];
        snprintf(n, sizeof n, "T%d", t + 1);
        if (ch < 16) snprintf(v, sizeof v, "CH %d", ch + 1); else snprintf(v, sizeof v, "OFF");
        bool sel = t == U.page_sel;
        gfx_text(x, y, n, 1, sel ? ORANGE : GREY);
        gfx_text(x, y + 11, v, 1, sel ? ORANGE : WHITE);
    }
    gfx_text(3, LCD_H - 9, "K1-K8 or turn, - +: channel", 1, GREY);
}

static void sound_label(int y)                       /* "STYLE 042 Lo-Fi 2" or "SCALE" + voicing */
{
    char b[32];
    if (g_pack != NO_PACK) snprintf(b, sizeof b, "STYLE %03d  %s", g_pack + 1, VOICE_NAMES[S.voicing]);
    else snprintf(b, sizeof b, "SCALE  %s", VOICE_NAMES[S.voicing]);
    gfx_text(3, y, b, 1, GREY);
}

/* 16 small boxes: tracks with notes filled, evolving ones in orange, the current one framed */
static void track_row(int y)
{
    for (int t = 0; t < 16; t++) {
        int x = 2 + t * 10;
        bool has = app_track_has_notes(t), evo = U.evolve >> t & 1;
        uint16_t c = evo ? ORANGE : has ? CYAN : RGB(40, 40, 40);
        if (t == U.track) gfx_fill(x - 1, y - 1, 10, 8, WHITE);
        gfx_fill(x, y, 8, 6, c);
    }
}

static void gen_page_draw(void)
{
    char t[24]; snprintf(t, sizeof t, "GENERATOR  T%d", U.track + 1);
    gfx_fill(0, 0, LCD_W, 13, RGB(110, 60, 0));
    gfx_text(3, 3, t, 1, WHITE);
    gfx_text(LCD_W - 40, 3, (U.evolve >> U.track & 1) ? "EVOLVE" : "", 1, ORANGE);
    for (int k = 0; k < 8; k++) {
        const char *name; char val[16];
        gen_page_item(k, &name, val, sizeof val);
        int x = (k & 3) * 40 + 2, y = k < 4 ? 17 : 47;
        gfx_text(x, y, name, 1, GREY);
        gfx_text(x, y + 11, val, 1, WHITE);
    }
}

static void home(void)
{
    const char *root = NOTE_NAMES[S.root];
    int x = gfx_text(4, 20, root, 3, ORANGE) + 6;
    const char *name = sound_name(S.sound);
    int sc = fit_scale(name, LCD_W - x - 3, 2);
    gfx_text(x, sc == 2 ? 24 : 27, name, sc, WHITE);
    sound_label(48);
    track_row(59);
}

/* one octave of keys: scale tones dotted, sounding pitch classes lit */
static void mini_keys(int x0, int y0)
{
    static const int8_t WHITE_PC[7] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int8_t BLACK_PC[5] = { 1, 3, 6, 8, 10 }, BLACK_X[5] = { 6, 15, 33, 42, 51 };
    uint16_t sounding = fx_sounding(), mask = SCALES[T.scale].mask;
    for (int i = 0; i < 7; i++) {
        int pc = WHITE_PC[i], x = x0 + i * 9;
        bool in = mask >> ((pc - T.root + 12) % 12) & 1;
        gfx_fill(x, y0, 8, 22, (sounding >> pc & 1) ? ORANGE : RGB(220, 220, 220));
        if (in && !(sounding >> pc & 1)) gfx_fill(x + 3, y0 + 17, 2, 2, BAR);
    }
    for (int i = 0; i < 5; i++) {
        int pc = BLACK_PC[i], x = x0 + BLACK_X[i];
        bool in = mask >> ((pc - T.root + 12) % 12) & 1;
        gfx_fill(x, y0, 6, 13, (sounding >> pc & 1) ? ORANGE : RGB(20, 20, 20));
        if (in && !(sounding >> pc & 1)) gfx_fill(x + 2, y0 + 9, 2, 2, RGB(200, 200, 200));
    }
}

static void chord_view(void)
{
    int sc = fit_scale(U.chord_name, 92, 3);
    gfx_text(4, sc == 3 ? 22 : 26, U.chord_name, sc, FN_COL[U.chord_fn % 3]);
    mini_keys(96, 22);
    sound_label(52);
}

static void note_view(void)
{
    char b[8];
    snprintf(b, sizeof b, "%s%d", NOTE_NAMES[U.last_note % 12], U.last_note / 12 - 1);
    gfx_text(4, 22, b, 3, WHITE);
    mini_keys(96, 22);
    sound_label(52);
}

static void popup_draw(void)
{
    gfx_fill(0, 14, LCD_W, 54, RGB(10, 10, 10));
    gfx_text(4, 18, U.pop_title, 1, CYAN);
    if (U.pop_tag[0]) gfx_text(LCD_W - gfx_text_width(U.pop_tag, 1) - 4, 18, U.pop_tag, 1, ORANGE);
    int sc = fit_scale(U.pop_value, LCD_W - 8, 2);
    gfx_text(4, sc == 2 ? 34 : 38, U.pop_value, sc, WHITE);
}

static void menu_draw(void)
{
    gfx_fill(0, 0, LCD_W, 13, RGB(70, 30, 90));
    gfx_text(3, 3, "MENU", 1, WHITE);
    char pos[8]; snprintf(pos, sizeof pos, "%d/%d", U.menu_sel + 1, menu_count());
    gfx_text(LCD_W - gfx_text_width(pos, 1) - 3, 3, pos, 1, WHITE);
    for (int r = -1; r <= 1; r++) {                  /* the setting, with its neighbours above and below */
        int i = U.menu_sel + r;
        if (i < 0 || i >= menu_count()) continue;
        const char *name; char val[24];
        menu_item(i, &name, val, sizeof val);
        int y = 32 + r * 15;
        uint16_t c = r ? DIM : WHITE;
        gfx_text(4, y, name, 1, c);
        gfx_text(LCD_W - gfx_text_width(val, 1) - 4, y, val, 1, r ? DIM : ORANGE);
    }
    gfx_text(3, LCD_H - 9, "turn: item   - +: value", 1, GREY);
}

static void arp_page_draw(void)
{
    gfx_fill(0, 0, LCD_W, 13, RGB(0, 70, 90));
    gfx_text(3, 3, S.arp_on ? "ARP PAGE  (on)" : "ARP PAGE  (off)", 1, WHITE);
    for (int k = 0; k < 8; k++) {
        const char *name; char val[16];
        arp_page_item(k, &name, val, sizeof val);
        int x = (k & 3) * 40 + 2, y = k < 4 ? 17 : 47;
        gfx_text(x, y, name, 1, GREY);
        gfx_text(x, y + 11, val, 1, WHITE);
    }
}

void ui_draw(void)
{
    gfx_clear(BG);
    if (U.page == PAGE_SETUP) { setup_page_draw(); return; }
    if (U.page) { project_page_draw(); return; }
    if (U.menu_open) { menu_draw(); return; }
    if (U.arp_page) { arp_page_draw(); return; }
    if (U.gen_hold && (U.gen_used || g_ms - U.gen_since > 300)) { gen_page_draw(); return; }
    top_bar();
    if ((int32_t)(U.pop_until - g_ms) > 0) popup_draw();
    else if (app_pad_held() || (int32_t)(U.chord_until - g_ms) > 0) chord_view();
    else if ((int32_t)(U.note_until - g_ms) > 0) note_view();
    else home();
    bottom_line();
}
