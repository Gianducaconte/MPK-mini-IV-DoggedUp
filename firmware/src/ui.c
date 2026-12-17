/* MPK mini IV DoggedUp: the 160 x 80 screen. The same code draws the keyboard's screen and, on the computer, the
 * design pictures (design/shots.c, `make shots`).
 *
 * Colour: one hue. A soft orange ground, dark orange ink, and the tones between them for soft edges and faded marks.
 * Type: Barlow (SIL OFL), smooth, in four sizes (fonts.h, made by design/mkfont.py). Shapes: rounded.
 * Main screen: key, scale, pattern, track, tempo, and the loop as a bar (one segment per bar) that fills while it
 * plays, red while it records. Everything else comes up when it is touched and goes away. */
#include "app.h"
#include "board.h"
#include "settings.h"
#include "tempo.h"
#include "packs.h"
#include "fx.h"
#include "usb.h"
#include "fonts.h"
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t r, g, b; } col_t;
static const col_t GROUND = { 255, 172, 88 }, INK = { 70, 22, 0 };
static const col_t RED = { 214, 30, 22 };            /* the one other colour: recording */
static col_t tone(int k) { col_t c = { (uint8_t)(GROUND.r + (INK.r - GROUND.r) * k / 100), (uint8_t)(GROUND.g + (INK.g - GROUND.g) * k / 100),
                                       (uint8_t)(GROUND.b + (INK.b - GROUND.b) * k / 100) }; return c; }   /* k % of the way to ink */
#define FAINT tone(22)
#define SOFT  tone(45)

static uint16_t px(col_t c) { uint16_t v = (uint16_t)(((c.r & 0xF8) << 8) | ((c.g & 0xFC) << 3) | (c.b >> 3)); return (uint16_t)(v >> 8 | v << 8); }
static col_t mixc(col_t a, col_t b, int t, int n)
{
    col_t c = { (uint8_t)(a.r + (b.r - a.r) * t / n), (uint8_t)(a.g + (b.g - a.g) * t / n), (uint8_t)(a.b + (b.b - a.b) * t / n) }; return c;
}
static void fill(int x, int y, int w, int h, col_t c)   /* clipped once, then plain rows: a frame is drawn between notes */
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    if (w <= 0 || h <= 0) return;
    uint16_t v = px(c);
    for (int j = y; j < y + h; j++) { uint16_t *p = &lcd_fb[j][x]; for (int i = 0; i < w; i++) p[i] = v; }
}
static void blend(int x, int y, col_t fg, col_t bg, int a, int n)   /* a / n of fg over bg */
{
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H || a <= 0) return;
    lcd_fb[y][x] = px(a >= n ? fg : mixc(bg, fg, a, n));
}

/* ------------------------------------------------------------------ smooth text */
static const glyph_t *glyph(const font_t *f, char ch)
{
    const char *p = ch ? strchr(f->chars, ch) : NULL;
    if (!p) p = strchr(f->chars, ' ');
    return p ? &f->g[p - f->chars] : NULL;
}
static int track_of(const font_t *f, char ch) { return (ch == ' ' ? 2 : 0) + (f == &F_SMALL ? 1 : 0); }   /* letter and word spacing */
static int text_w(const font_t *f, const char *s)
{
    int w = 0;
    for (const char *c = s; *c; c++) { const glyph_t *g = glyph(f, *c); if (g) w += g->adv + track_of(f, *c); }
    return w > 0 && f == &F_SMALL ? w - 1 : w;
}
static int text(const font_t *f, int x, int base, const char *s, col_t fg, col_t bg)   /* returns the pen after it */
{
    uint16_t lut[16];                                     /* the 15 shades between bg and fg, worked out once */
    for (int a = 1; a < 16; a++) lut[a] = px(mixc(bg, fg, a, 15));
    for (; *s; s++) {
        const glyph_t *g = glyph(f, *s);
        if (!g) continue;
        const uint8_t *d = f->data + g->off;
        for (int j = 0; j < g->h; j++) {
            int yy = base + g->y + j;
            if (yy < 0 || yy >= LCD_H) continue;
            for (int i = 0; i < g->w; i++) {
                int k = j * g->w + i, a = (d[k >> 1] >> ((k & 1) ? 0 : 4)) & 15, xx = x + g->x + i;
                if (a && xx >= 0 && xx < LCD_W) lcd_fb[yy][xx] = lut[a];
            }
        }
        x += g->adv + track_of(f, *s);
    }
    return x;
}
static void text_r(const font_t *f, int xr, int base, const char *s, col_t fg, col_t bg) { text(f, xr - text_w(f, s), base, s, fg, bg); }
static void text_clip(const font_t *f, int x, int base, const char *s, int xmax, col_t fg, col_t bg)   /* whole glyphs up to xmax */
{
    char one[2] = { 0, 0 };
    for (; *s; s++) {
        one[0] = *s;
        const glyph_t *g = glyph(f, *s);
        if (!g || x + g->x + g->w > xmax) break;
        x = text(f, x, base, one, fg, bg);
    }
}
static void text_c(const font_t *f, int xc, int base, const char *s, col_t fg, col_t bg) { text(f, xc - text_w(f, s) / 2, base, s, fg, bg); }
static const char *lower(const char *s)              /* labels are lowercase: narrower, calmer */
{
    static char b[4][32]; static int k;
    char *o = b[k++ & 3]; int i = 0;
    for (; s[i] && i < 31; i++) o[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    o[i] = 0; return o;
}
static void label(int x, int base, const char *s, col_t fg, col_t bg) { text(&F_SMALL, x, base, lower(s), fg, bg); }
static void label_r(int xr, int base, const char *s, col_t fg, col_t bg) { text_r(&F_SMALL, xr, base, lower(s), fg, bg); }
static bool huge_ok(const char *s) { for (; *s; s++) if (!strchr(F_HUGE.chars, *s)) return false; return true; }
static const font_t *fit(const char *s, int w)        /* the biggest size that fits (huge only for its characters) */
{
    if (huge_ok(s) && text_w(&F_HUGE, s) <= w) return &F_HUGE;
    if (text_w(&F_BIG, s) <= w) return &F_BIG;
    if (text_w(&F_MED, s) <= w) return &F_MED;
    return &F_SMALL;
}

/* ------------------------------------------------------------------ rounded shapes */
static void rbox(int x, int y, int w, int h, int r, col_t c, col_t bg)   /* filled, corners of radius r, smooth */
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    fill(x + r, y, w - 2 * r, h, c);
    fill(x, y + r, r, h - 2 * r, c); fill(x + w - r, y + r, r, h - 2 * r, c);
    for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
        int cov = 0;                                      /* 4 x 4 samples against the corner's circle */
        for (int sj = 0; sj < 4; sj++) for (int si = 0; si < 4; si++) {
            int dx = (r - i) * 4 - si - 2, dy = (r - j) * 4 - sj - 2;
            if (dx * dx + dy * dy <= r * r * 16) cov++;
        }
        blend(x + i, y + j, c, bg, cov, 16);              /* the four corners, mirrored */
        blend(x + w - 1 - i, y + j, c, bg, cov, 16);
        blend(x + i, y + h - 1 - j, c, bg, cov, 16);
        blend(x + w - 1 - i, y + h - 1 - j, c, bg, cov, 16);
    }
}
static void rline(int x, int y, int w, int h, col_t c, col_t bg) { if (w > 0) rbox(x, y, w, h, h / 2 < 2 ? h / 2 : 2, c, bg); }   /* a note */
static void dot(int cx, int cy, int r, col_t c, col_t bg) { rbox(cx - r, cy - r, 2 * r + 1, 2 * r + 1, r, c, bg); }

/* ------------------------------------------------------------------ the loop bar: one segment per bar */
static int loop_bars(void) { int b = LOOP.length / LOOP_BAR; return b < 1 ? 1 : b; }
static void loop_bar(int x, int y, int w)
{
    int bars = loop_bars(), gap = bars > 8 ? 2 : 3, sw = (w - gap * (bars - 1)) / bars;
    bool rec = LOOP.recording, armed = U.rec_armed;
    int h = rec ? 5 : 3, yy = rec ? y - 1 : y;          /* recording: red, and a little thicker */
    col_t full = rec ? RED : INK, rest = rec ? mixc(GROUND, RED, 30, 100) : armed && ((g_ms / 250) & 1) ? SOFT : FAINT;
    uint32_t done = LOOP.playing ? (uint32_t)(LOOP.pos % LOOP.length) * (uint32_t)(sw * bars) / LOOP.length : 0;   /* the pattern's round */
    for (int b = 0; b < bars; b++) {
        int bx = x + b * (sw + gap);
        rline(bx, yy, sw, h, rest, GROUND);
        int f = (int)done - b * sw;                       /* how much of this bar has played */
        if (f > 0) rline(bx, yy, f > sw ? sw : f, h, full, GROUND);
    }
}

/* ------------------------------------------------------------------ main screen */
static void label_value(int x, const char *lab, const char *val)   /* a column: small label, big value */
{
    label(x, 37, lab, SOFT, GROUND);
    text(&F_BIG, x, 63, val, INK, GROUND);
}
static void home(void)
{
    char key[4]; snprintf(key, sizeof key, "%s", NOTE_NAMES[S.root % 12]);   /* the key and the scale or style */
    int x = text(&F_BIG, 6, 24, key, INK, GROUND) + 6;
    const char *st = app_track_has_notes(U.track) ? "notes" : "empty";   /* the current track, top right (short:
                                                                              the style's name keeps its room) */
    int sx = LCD_W - 6 - (usb_mounted() ? 0 : 6) - text_w(&F_SMALL, st);
    label(sx, 22, st, SOFT, GROUND);
    const char *name = sound_name(S.sound);
    text_clip(text_w(&F_MED, name) <= sx - 5 - x ? &F_MED : &F_SMALL, x, 23, name, sx - 5, INK, GROUND);
    char p[6], t[6], b[6];                                /* where you are and how fast */
    snprintf(p, sizeof p, "%d", U.pattern + 1); snprintf(t, sizeof t, "%d", U.track + 1); snprintf(b, sizeof b, "%d", tempo_bpm_display());
    label_value(6, "pattern", p);
    if (app_unsaved()) dot(6 + text_w(&F_BIG, p) + 3, 46, 2, INK, GROUND);   /* unsaved changes: SHIFT + OCT+ saves */
    if (U.pattern_q >= 0) { char q[6]; snprintf(q, sizeof q, ">%d", U.pattern_q + 1); text(&F_MED, 9 + text_w(&F_BIG, p), 63, q, (g_ms / 300) & 1 ? INK : SOFT, GROUND); }
    label_value(62, "track", t);
    label_value(108, tempo_clockin() || tempo_external() ? "synced" : "tempo", b);   /* following a clock: synced */
    loop_bar(6, 72, LCD_W - 12);
}

/* ------------------------------------------------------------------ something changed: a label and a big value */
static void popup_value(void)
{
    label(6, 13, U.pop_title, SOFT, GROUND);
    if (U.pop_tag[0]) label_r(LCD_W - 6, 13, U.pop_tag, SOFT, GROUND);
    const font_t *f = fit(U.pop_value, LCD_W - 12);
    text_clip(f, 6, f == &F_HUGE ? 58 : f == &F_BIG ? 52 : 46, U.pop_value, LCD_W - 4, INK, GROUND);
    loop_bar(6, 72, LCD_W - 12);
}
static void popup_track(void)
{
    char n[4], c[12];
    snprintf(n, sizeof n, "%d", U.track + 1);
    uint8_t ch = S.track_ch[U.track];
    if (ch < 16) snprintf(c, sizeof c, "CH %d", ch + 1); else snprintf(c, sizeof c, "OFF");
    label(6, 13, "track", SOFT, GROUND);
    int x = text(&F_HUGE, 4, 58, n, INK, GROUND) + 10;
    text(&F_MED, x, 44, c, INK, GROUND);
    char s[28]; uint8_t b = S.track_len[U.track];   /* and its own bars, if it has them */
    snprintf(s, sizeof s, "%s%s%s", app_track_has_notes(U.track) ? "has notes" : "empty", b ? ", " : "",
             b && b <= LOOP_LEN_COUNT ? LOOP_LEN_NAMES[b - 1] : "");
    text(&F_SMALL, x, 58, s, SOFT, GROUND);
    loop_bar(6, 72, LCD_W - 12);
}
static void keys(int x0, int y0)                      /* one octave; what sounds gets a dot */
{
    static const int8_t WPC[7] = { 0, 2, 4, 5, 7, 9, 11 }, BPC[5] = { 1, 3, 6, 8, 10 }, BX[5] = { 5, 12, 26, 33, 40 };
    uint16_t on = fx_sounding();
    for (int i = 0; i < 7; i++) {
        rbox(x0 + i * 7, y0, 6, 30, 1, FAINT, GROUND);
        rbox(x0 + i * 7 + 1, y0 + 1, 4, 28, 1, GROUND, FAINT);
        if (on >> WPC[i] & 1) dot(x0 + i * 7 + 2, y0 + 23, 2, INK, GROUND);
    }
    for (int i = 0; i < 5; i++) {
        rbox(x0 + BX[i], y0, 4, 17, 1, INK, FAINT);
        if (on >> BPC[i] & 1) dot(x0 + BX[i] + 1, y0 + 12, 1, GROUND, INK);
    }
}
static void popup_chord(void)
{
    label(6, 13, "chord", SOFT, GROUND);
    text(text_w(&F_BIG, U.chord_name) <= 96 ? &F_BIG : &F_MED, 6, 52, U.chord_name, INK, GROUND);
    keys(108, 18);
    loop_bar(6, 72, LCD_W - 12);
}
static void popup_note(void)
{
    char b[8]; snprintf(b, sizeof b, "%s%d", NOTE_NAMES[U.last_note % 12], U.last_note / 12 - 1);
    label(6, 13, "note", SOFT, GROUND);
    text(&F_BIG, 6, 52, b, INK, GROUND);
    keys(108, 18);
    loop_bar(6, 72, LCD_W - 12);
}

/* ------------------------------------------------------------------ smooth lines: icons and the effect pictures */
static float fmn(float a, float b) { return a < b ? a : b; }   /* small maths of our own: no maths library */
static float fmx(float a, float b) { return a > b ? a : b; }
static int flo(float v) { int i = (int)v; return (float)i > v ? i - 1 : i; }
static float fracf(float v) { return v - (float)flo(v); }
static float sin_deg(float d)                         /* Bhaskara's formula: within 0.002, plenty for a picture */
{
    d -= 360.0f * (float)flo((d + 180.0f) / 360.0f);  /* into -180..180 */
    float x = d < 0 ? -d : d, v = 4 * x * (180 - x) / (40500 - x * (180 - x));
    return d < 0 ? -v : v;
}
static int green(uint16_t v) { v = (uint16_t)(v >> 8 | v << 8); return (v >> 5) & 63; }   /* one hue: green tells light */
static void cover(int x, int y, col_t fg, col_t bg, int a, int n)   /* a / n of fg; where lines cross, the stronger stays */
{
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H || a <= 0) return;
    uint16_t v = px(a >= n ? fg : mixc(bg, fg, a, n));
    bool darker = fg.g < bg.g;
    if (darker ? green(lcd_fb[y][x]) < green(v) : green(lcd_fb[y][x]) > green(v)) return;
    lcd_fb[y][x] = v;
}
static void stroke(float x0, float y0, float x1, float y1, float r, col_t c, col_t bg)   /* a smooth line, round ends */
{
    int xa = flo(fmn(x0, x1) - r - 1), xb = flo(fmx(x0, x1) + r + 1) + 1;
    int ya = flo(fmn(y0, y1) - r - 1), yb = flo(fmx(y0, y1) + r + 1) + 1;
    float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) {
        float qx = x + 0.5f, qy = y + 0.5f, t = l2 > 0 ? ((qx - x0) * dx + (qy - y0) * dy) / l2 : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float ex = qx - (x0 + t * dx), ey = qy - (y0 + t * dy), cov = r + 0.5f - __builtin_sqrtf(ex * ex + ey * ey);
        if (cov > 0) cover(x, y, c, bg, cov >= 1 ? 16 : (int)(cov * 16), 16);
    }
}
static void arc(float cx, float cy, float rad, float a0, float a1, float r, col_t c, col_t bg)   /* degrees, as segments */
{
    int n = 10;
    for (int i = 0; i < n; i++) {
        float t0 = a0 + (a1 - a0) * i / n, t1 = a0 + (a1 - a0) * (i + 1) / n;
        stroke(cx + rad * sin_deg(t0 + 90), cy - rad * sin_deg(t0), cx + rad * sin_deg(t1 + 90), cy - rad * sin_deg(t1), r, c, bg);
    }
}
static void wave(float x, float y, int w, float period, float amp, float r, col_t c)   /* a sine travelling right */
{
    float ph = -(float)(g_ms % 60000u) * 10.8f / period, y0 = y + amp * sin_deg(ph);   /* 0.03 px / ms, any period */
    for (int i = 2; i <= w; i += 2) {
        float y1 = y + amp * sin_deg(ph + 360.0f * (float)i / period);
        stroke(x + (float)(i - 2), y0, x + (float)i, y1, r, c, GROUND);
        y0 = y1;
    }
}
static float beats(void) { return (float)(g_ms % 600000u) * (float)tempo_bpm_display() / 60000.0f; }   /* moves with the tempo */
static uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }

/* ------------------------------------------------------------------ effects: a picture of what each one does
 * Time runs to the right, pitch goes up. The pictures move with the tempo, so the effect is seen doing its job. */
static const char *const FXN[FXV_COUNT] = { "Mod wheel", "Strum", "Octaver", "Echo", "Ratchet", "Gate", "Drift", "Shift",
                                            "Harmony", "Stutter", "Speed", "Bloom", "Wheel off" };
static const char *const BLOOM_NAMES[FX_BLOOM_MAX + 1] = { "Off", "Octave", "+ Fifth", "+ Ninth", "Sparkle" };
static void fx_value(int fx, char *v, int n)
{
    static const char *const ST[5] = { "Off", "1/4", "1/8", "1/16", "1/32" }, *const SP[3] = { "Half", "Normal", "Double" };
    switch (fx) {
    case FXV_MOD:     snprintf(v, (size_t)n, "%d", U.wheel_pos); break;
    case FXV_STRUM:   if (S.fx_strum) snprintf(v, (size_t)n, "%d ms", S.fx_strum); else snprintf(v, (size_t)n, "Off"); break;
    case FXV_OCTAVER: snprintf(v, (size_t)n, "%s", OCTAVER_NAMES[S.fx_octaver % OCT_COUNT]); break;
    case FXV_ECHO:    if (S.fx_echo) snprintf(v, (size_t)n, "x%d", S.fx_echo); else snprintf(v, (size_t)n, "Off"); break;
    case FXV_RATCHET: if (S.fx_ratchet) snprintf(v, (size_t)n, "x%d", S.fx_ratchet + 1); else snprintf(v, (size_t)n, "Off"); break;
    case FXV_GATE:    snprintf(v, (size_t)n, "%s", GATE_NAMES[S.fx_gate % GATE_PATTERNS]); break;
    case FXV_DRIFT:   if (S.fx_drift) snprintf(v, (size_t)n, "+-%d", S.fx_drift); else snprintf(v, (size_t)n, "Off"); break;
    case FXV_SHIFT:   if (S.fx_shift) snprintf(v, (size_t)n, "%+d", S.fx_shift); else snprintf(v, (size_t)n, "Off"); break;
    case FXV_HARMONY: snprintf(v, (size_t)n, "%s", HARMONY_NAMES[S.fx_harmony % HARM_COUNT]); break;
    case FXV_STUTTER: snprintf(v, (size_t)n, "%s", ST[app_stutter() % 5]); break;
    case FXV_SPEED:   snprintf(v, (size_t)n, "%s", SP[S.fx_speed % 3]); break;
    case FXV_BLOOM:   snprintf(v, (size_t)n, "%s", BLOOM_NAMES[S.fx_bloom % (FX_BLOOM_MAX + 1)]); break;
    default:          snprintf(v, (size_t)n, "Off"); break;
    }
}

/* the mod wheel itself, from the front: its ridges roll as it turns; a dot beside it shows the value */
static void wheel_pic(int X, int Y, int W, int H, bool off)
{
    int cx = X + W / 2 - 6, w = 22, x0 = cx - w / 2;
    rbox(x0, Y, w, H, 8, off ? FAINT : SOFT, GROUND);
    rbox(x0 + 2, Y + 2, w - 4, H - 4, 7, off ? GROUND : FAINT, off ? FAINT : SOFT);
    if (off) { stroke((float)x0 - 4, (float)(Y + H - 4), (float)(x0 + w + 4), (float)Y + 4, 1.3f, INK, GROUND); return; }
    float roll = (float)U.wheel_pos * 0.45f, span = (float)(H - 10);
    for (int i = 0; i < 9; i++) {                     /* ridges: dark at the middle, fading round the curve */
        float t = fracf(((float)i * 6.0f + roll) / (span + 4)) * (span + 4);
        if (t > span) continue;
        float y = (float)(Y + H - 5) - t, edge = (t - span / 2) / (span / 2);
        int k = 85 - (int)(55 * edge * edge);
        stroke((float)x0 + 5, y, (float)(x0 + w - 5), y, 0.7f, tone(k), FAINT);
    }
    int mx = x0 + w + 9, vy = Y + H - 3 - U.wheel_pos * (H - 6) / 127;
    stroke((float)mx, (float)Y + 3, (float)mx, (float)(Y + H - 3), 0.5f, FAINT, GROUND);
    dot(mx, vy, 2, INK, GROUND);
}

/* six strings, the low one at the bottom and thickest; a plucked string shakes and settles */
static void strings(int X, int Y, int W, int H, int n, const uint32_t *pluck)
{
    for (int i = 0; i < 6; i++) {
        float y = (float)(Y + H - 4) - (float)i * (float)(H - 8) / 5.0f, r = 1.15f - (float)i * 0.11f;
        uint32_t age = pluck ? g_ms - pluck[i] : 100000u;
        col_t c = i < n ? INK : FAINT;
        float amp = i < n && age < 800 ? 3.2f * (1.0f - (float)age / 800.0f) : 0;
        if (amp < 0.1f) { stroke((float)X, y, (float)(X + W), y, r, c, GROUND); continue; }
        float swing = amp * sin_deg((float)age * 2.3f), y0 = y;
        for (int x = 3; x <= W; x += 3) {
            float y1 = y + swing * sin_deg(180.0f * (float)x / (float)W);
            stroke((float)(X + x - 3), y0, (float)(X + x), y1, r, c, GROUND);
            y0 = y1;
        }
    }
}
static void pick_shape(float x, float y)              /* a guitar pick: round shoulders, its tip on the strings */
{
    for (int a = -70; a <= 70; a += 14) {             /* fanned from the tip to the round back: a filled, soft shape */
        float bx = x + 3 + 5.0f * sin_deg((float)a + 90), by = y + 7.0f * sin_deg((float)a);
        stroke(x - 8, y, bx, by, 1.2f, INK, GROUND);
    }
    arc(x + 3, y, 6.0f, -75, 75, 1.4f, INK, GROUND);
    dot((int)(x + 2), (int)y, 1, SOFT, INK);         /* the grip */
}

static void leaf(float x, float y, float dx, float dy)   /* a leaf from the stem: thin, fat, thin */
{
    stroke(x, y, x + dx * 0.3f, y + dy * 0.3f - 1, 1.0f, SOFT, GROUND);
    stroke(x + dx * 0.3f, y + dy * 0.3f - 1, x + dx * 0.7f, y + dy * 0.7f - 1, 1.8f, SOFT, GROUND);
    stroke(x + dx * 0.7f, y + dy * 0.7f - 1, x + dx, y + dy, 0.8f, SOFT, GROUND);
}
static void fx_picture(int fx, int X, int Y, int W, int H, bool wheel)
{
    static const int8_t MEL[6] = { 0, 4, 7, 4, 9, 5 };
    float b = beats();
    int mid = Y + H / 2;
    switch (fx) {
    case FXV_MOD: case FXV_OFF: wheel_pic(X, Y, W, H, fx == FXV_OFF); break;
    case FXV_STRUM:
        if (wheel) {                                  /* the wheel is the pick: up and down across the chord's strings */
            strings(X, Y, W - 12, H, U.strings, U.pluck_ms);
            pick_shape((float)(X + W - 8), (float)(Y + H - 2) - (float)U.wheel_pos * (float)(H - 4) / 127.0f);
        } else {                                      /* the knob spreads the chord: one stroke a beat, the strings in turn */
            uint32_t beat_ms = 60000u / (tempo_bpm_display() ? tempo_bpm_display() : 120), t = g_ms % beat_ms, pl[6];
            for (int i = 0; i < 6; i++) {
                uint32_t at = (uint32_t)i * S.fx_strum * 3;   /* three times slower than it sounds, to be seen */
                pl[i] = t >= at ? g_ms - (t - at) : g_ms - 100000u;
            }
            strings(X, Y, W, H, 6, pl);
            for (int i = 0; i < 6; i++) {             /* where the pick crossed each string, in time */
                float x = (float)X + 6 + (float)(i * S.fx_strum) * (float)(W - 12) / 300.0f;
                float y = (float)(Y + H - 4) - (float)i * (float)(H - 8) / 5.0f;
                dot((int)(x + 0.5f), (int)(y + 0.5f), 2, t >= (uint32_t)i * S.fx_strum * 3 ? INK : SOFT, GROUND);
            }
        }
        break;
    case FXV_OCTAVER: {                               /* the note as a wave; an octave up is twice as dense, down half */
        static const int8_t UP[OCT_COUNT] = { 0, 1, 0, 2, 0, 1 }, DN[OCT_COUNT] = { 0, 0, 1, 0, 2, 1 };
        int m = S.fx_octaver % OCT_COUNT;
        if (UP[m]) wave((float)X, (float)(mid - 15), W, UP[m] == 2 ? 8.0f : 16.0f, 3.5f, 0.9f, INK);
        wave((float)X, (float)mid, W, 32.0f, 5.0f, 1.2f, m ? SOFT : INK);
        if (DN[m]) wave((float)X, (float)(mid + 15), W, DN[m] == 2 ? 128.0f : 64.0f, 5.5f, 1.4f, INK);
        break; }
    case FXV_ECHO: {                                  /* a spiral: each repeat a step higher, smaller, fainter */
        int n = S.fx_echo, steps = n ? n : 1;
        float t = fracf(b / (0.75f * (float)(n + 2))) * (float)(n + 2);   /* repeats come a dotted eighth apart */
        int shown = (int)t;
        float sx = (float)(W - 12) / (float)steps, sy = fmn(5.0f, 30.0f / (float)steps);
        for (int k = 1; k <= n; k++)
            stroke((float)X + 5 + sx * (float)(k - 1), (float)(mid + 12) - sy * (float)(k - 1),
                   (float)X + 5 + sx * (float)k, (float)(mid + 12) - sy * (float)k, 0.5f, FAINT, GROUND);
        for (int k = n; k >= 0; k--) {
            float x = (float)X + 5 + sx * (float)k, y = (float)(mid + 12) - sy * (float)k;
            int r = 4 - k * 3 / (steps + 1);
            col_t c = k > shown ? FAINT : tone(100 - k * 70 / (steps + 1));
            dot((int)x, (int)y, r, c, GROUND);
            if (k == shown) arc(x, y, (float)r + 2 + fracf(t) * 8, 0, 360, 0.5f, tone(60 - (int)(fracf(t) * 45)), GROUND);
        }
        break; }
    case FXV_RATCHET: {                               /* the stick comes down again and again, a little softer each time */
        int r = S.fx_ratchet + 1, hit = (int)(fracf(b) * (float)r * 1.6f);
        rline(X, Y + H - 5, W, 4, FAINT, GROUND);     /* the note it repeats */
        for (int k = 0; k < r; k++) {
            float x = (float)X + 5 + (float)k * (float)(W - 10) / (float)(r > 1 ? r - 1 : 1), h = (float)(H - 12);
            for (int j = 0; j < k; j++) h = h * 7 / 8;
            col_t c = k == hit ? INK : k < hit ? SOFT : FAINT;
            stroke(x, (float)(Y + H - 8), x, (float)(Y + H - 8) - h, 1.3f, c, GROUND);
            dot((int)x, (int)((float)(Y + H - 8) - h), 2, c, GROUND);
        }
        break; }
    case FXV_GATE: {                                  /* the held chord as a band, cut into 16 steps; the open ones pass */
        uint16_t bits = fx_gate_bits(S.fx_gate);
        int sw = (W - 3) / 16, cur = (int)(b * 4) % 16;
        for (int st = 0; st < 16; st++) {
            int x = X + st * sw + st / 4;
            bool on = bits >> st & 1;
            if (st == cur && on) rbox(x, mid - 10, sw - 1, 20, 1, INK, GROUND);
            else rbox(x, mid - 6, sw - 1, 12, 1, on ? INK : FAINT, GROUND);
            if (st == cur) dot(x + sw / 2 - 1, mid + 14, 1, INK, GROUND);
        }
        break; }
    case FXV_DRIFT: {                                 /* where the notes may land: a band as wide as the drift */
        int d = S.fx_drift, hh = d * 3 > H / 2 - 2 ? H / 2 - 2 : d * 3;
        uint32_t beat = (uint32_t)b;
        if (d) rbox(X, mid - hh - 3, W, 2 * hh + 6, 5, tone(9), GROUND);
        for (int x = X; x < X + W; x += 6) fill(x, mid, 3, 1, FAINT);   /* the line they were played on */
        for (int i = 0; i < 6; i++) {
            int x = X + 2 + i * (W - 10) / 5;
            int y = d ? mid - ((int)(hash(beat * 8 + (uint32_t)i) % (2u * (uint32_t)d + 1)) - d) * hh / d : mid;
            if (y != mid) stroke((float)x + 3, (float)mid, (float)x + 3, (float)y, 0.5f, SOFT, GROUND);
            rline(x, y - 2, 7, 4, INK, GROUND);
        }
        break; }
    case FXV_SHIFT: {                                 /* the loop's tune moved up or down the scale's ladder */
        static const int8_t TUNE[4] = { 0, 2, -1, 1 };
        int sh = S.fx_shift, step = 3, by = mid + 1;
        for (int r = -7; r <= 7; r++) fill(X, by - r * step, r ? 2 : 4, 1, r ? FAINT : SOFT);   /* the ladder */
        for (int i = 0; i < 4; i++) {
            int x = X + 12 + i * (W - 14) / 4, w = (W - 14) / 4 - 3;
            if (sh) rline(x, by - TUNE[i] * step - 1, w, 3, FAINT, GROUND);
            rline(x, by - (TUNE[i] + sh) * step - 1, w, 3, INK, GROUND);
        }
        if (sh) {                                     /* an arrow, the way it went */
            float y0 = (float)by, y1 = (float)(by - sh * step), dir = sh > 0 ? 1.0f : -1.0f;
            stroke((float)X + 7, y0, (float)X + 7, y1, 0.8f, INK, GROUND);
            stroke((float)X + 7, y1, (float)X + 4, y1 + dir * 3, 0.8f, INK, GROUND);
            stroke((float)X + 7, y1, (float)X + 10, y1 + dir * 3, 0.8f, INK, GROUND);
        }
        break; }
    case FXV_HARMONY: {                               /* the tune and its shadow, a few steps away, cast a little behind */
        static const int8_t HI[HARM_COUNT] = { 0, 4, 5, 7, 9, -3, -5, 4 };
        int h = S.fx_harmony % HARM_COUNT, w = W / 6;
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < 6; i++) {
                int x0 = X + i * w, y = mid + 8 - MEL[i] * 2;
                if (pass == 0) {                      /* the shadows first, behind */
                    if (h) rline(x0 + 2, y - HI[h] * 2 + 1, w - 3, 4, SOFT, GROUND);
                    if (h == HARM_TRIAD) rline(x0 + 3, y - 14 + 2, w - 3, 4, FAINT, GROUND);
                } else rline(x0, y, w - 3, 4, INK, GROUND);
            }
        break; }
    case FXV_STUTTER: {                               /* a short slice of the loop, over and over: it jumps back each time */
        static const uint8_t SL[5] = { 16, 16, 8, 4, 2 };
        static const int8_t PH[16] = { 0, 3, 5, 7, 9, 7, 5, 3, 2, 4, 6, 8, 10, 8, 6, 4 };
        int s = app_stutter() % 5, sw = W / 16, len = SL[s];
        for (int st = 0; st < 16; st++) {
            int src = s ? st % len : st;
            rline(X + st * sw, mid + 10 - PH[src] * 2, sw - 1, 4, s ? (st < len ? INK : SOFT) : SOFT, GROUND);
            if (s && st && st % len == 0) arc((float)(X + st * sw) - 1, (float)(Y + 7), 3, 180, 0, 0.6f, SOFT, GROUND);
        }
        float at = s ? fracf(b * 4 / (float)len) * (float)len : fracf(b / 4) * 16;
        stroke((float)X + at * (float)sw, (float)Y + 4, (float)X + at * (float)sw, (float)(Y + H - 2), 0.6f, INK, GROUND);
        break; }
    case FXV_SPEED: {                                 /* a metronome: half time swings slower, double time faster */
        float sp = S.fx_speed == 0 ? 0.5f : S.fx_speed == 2 ? 2.0f : 1.0f, cx = (float)(X + W / 2), base = (float)(Y + H - 2);
        stroke(cx - 15, base, cx - 6, (float)Y + 2, 0.9f, SOFT, GROUND);
        stroke(cx + 15, base, cx + 6, (float)Y + 2, 0.9f, SOFT, GROUND);
        stroke(cx - 15, base, cx + 15, base, 0.9f, SOFT, GROUND);
        float a = 26.0f * sin_deg(b * 180.0f * sp), len = (float)(H - 12), pyv = base - 4;
        float ex = cx + len * sin_deg(a), ey = pyv - len * sin_deg(a + 90);
        stroke(cx, pyv, ex, ey, 1.0f, INK, GROUND);
        dot((int)(cx + len * 0.62f * sin_deg(a)), (int)(pyv - len * 0.62f * sin_deg(a + 90)), 3, INK, GROUND);
        dot((int)cx, (int)pyv, 1, INK, GROUND);
        break; }
    case FXV_BLOOM: {                                 /* a flower opening, as open-mpk4 draws it: a ring of petals for each
                                                         layer (octave, fifth, ninth), turning with the music, sparkles at
                                                         the top */
        int lv = S.fx_bloom % (FX_BLOOM_MAX + 1);
        float cx = (float)(X + W / 2), cy = (float)(Y + 18), rot = b * 22.5f;   /* a quarter turn every four beats */
        stroke(cx, cy + 6, cx + 1, (float)(Y + H - 8), 0.8f, SOFT, GROUND);     /* the stem, bending a little */
        stroke(cx + 1, (float)(Y + H - 8), cx, (float)(Y + H), 0.8f, SOFT, GROUND);
        leaf(cx + 1, (float)(Y + H - 6), -9, -4);
        leaf(cx + 1, (float)(Y + H - 11), 8, -5);
        for (int k = 3; k >= 1; k--) {                /* outer rings first: 5 broad petals, then 10, then 15 seeds */
            int n = 5 * k;
            bool on = k <= lv;
            float turn = (k & 1) ? rot : -rot;
            for (int i = 0; i < n; i++) {
                float a = turn + 360.0f * (float)i / (float)n + (k == 2 ? 18.0f : 0), ux = sin_deg(a + 90), uy = sin_deg(a);
                if (k == 1) stroke(cx + 4 * ux, cy - 4 * uy, cx + 9 * ux, cy - 9 * uy, on ? 2.6f : 2.0f, on ? INK : FAINT, GROUND);
                else if (k == 2) stroke(cx + 10 * ux, cy - 10 * uy, cx + 13 * ux, cy - 13 * uy, 1.4f, on ? SOFT : FAINT, GROUND);
                else dot((int)(cx + 16 * ux + 0.5f), (int)(cy - 16 * uy + 0.5f), on ? 1 : 0, on ? INK : FAINT, GROUND);
            }
        }
        dot((int)cx, (int)cy, 3, lv ? SOFT : FAINT, GROUND);                    /* the heart */
        dot((int)cx, (int)cy, 1, lv ? INK : SOFT, lv ? SOFT : FAINT);
        if (lv == FX_BLOOM_MAX)                       /* sparkles round it, each twinkling on its own sixteenth */
            for (int k = 0; k < 10; k++) {
                int tw = ((int)(b * 4) + k * 3) & 3;
                float a = rot * 3 + 36.0f * (float)k, x = cx + 24 * sin_deg(a + 90), y = cy - 17 * sin_deg(a);
                if (tw == 0) { stroke(x - 2.5f, y, x + 2.5f, y, 0.5f, INK, GROUND); stroke(x, y - 2.5f, x, y + 2.5f, 0.5f, INK, GROUND); }
                else if (tw == 2) dot((int)x, (int)y, 0, SOFT, GROUND);
            }
        break; }
    default: break;
    }
}
static void fx_screen(int fx, bool from_wheel)
{
    bool own = from_wheel && fx == U.wheel_fx;       /* the wheel's setting on its track, not the pattern's */
    if (own) app_wheel_swap();
    char v[24]; fx_value(fx, v, sizeof v);
    label(6, 13, FXN[fx % FXV_COUNT], SOFT, GROUND);
    if (from_wheel && fx != FXV_OFF && fx != FXV_MOD) {   /* the wheel acts on one track: say which */
        char t[16]; snprintf(t, sizeof t, fx == FXV_STUTTER || fx == FXV_SPEED ? "on the wheel" : "wheel, T%d", U.track + 1);
        label_r(LCD_W - 6, 13, t, SOFT, GROUND);
    }
    if (fx == FXV_STRUM && from_wheel) snprintf(v, sizeof v, "%s", U.strings ? U.chord_name : "Hold a pad");
    const font_t *f = fit(v, 68);
    if (f == &F_HUGE) f = &F_BIG;
    text_clip(f, 6, f == &F_BIG ? 52 : 46, v, 80, INK, GROUND);
    fx_picture(fx, 84, 22, 70, 48, from_wheel);
    if (own) app_wheel_swap();
}

/* SHIFT + mod wheel: the list rolls with the wheel; the one in the band is what the wheel will play */
static void picker(void)
{
    int sel = ((int)U.wheel_pos * FXV_COUNT) / 128;
    if (sel >= FXV_COUNT) sel = FXV_COUNT - 1;
    rbox(2, 30, 78, 21, 5, INK, GROUND);
    for (int d = -2; d <= 2; d++) {
        int i = sel - d;                                  /* the wheel's bottom is the list's first effect */
        if (i < 0 || i >= FXV_COUNT) continue;
        if (!d) text(&F_MED, 9, 46, FXN[i], GROUND, INK);
        else text(&F_SMALL, 9, 44 + d * 17, FXN[i], d == 1 || d == -1 ? SOFT : FAINT, GROUND);
    }
    fx_picture(sel, 88, 12, 66, 46, true);
    char v[24]; fx_value(sel, v, sizeof v);
    if (sel == FXV_STRUM) snprintf(v, sizeof v, "a pick");
    if (sel == FXV_MOD) snprintf(v, sizeof v, "CC 1");
    if (sel == FXV_OFF) snprintf(v, sizeof v, "silent");
    text(&F_SMALL, 88, 74, v, SOFT, GROUND);
}

/* ------------------------------------------------------------------ SHIFT: the patterns, as the pads sit */
static void pattern_map(void)
{
    uint16_t stored = app_pattern_mask();
    int bank = U.bank_b ? 8 : 0;
    for (int i = 0; i < 8; i++) {
        int p = bank + i, x = 3 + (i & 3) * 39, y = 3 + (i >> 2) * 38, w = 36, h = 35;
        bool cur = p == U.pattern, q = p == U.pattern_q && ((g_ms / 200) & 1), has = stored >> p & 1;
        col_t c = cur || q ? INK : has ? FAINT : GROUND;
        if (!cur && !q && !has) { rbox(x, y, w, h, 5, FAINT, GROUND); rbox(x + 1, y + 1, w - 2, h - 2, 4, GROUND, FAINT); }
        else rbox(x, y, w, h, 5, c, GROUND);
        char n[4]; snprintf(n, sizeof n, "%d", p + 1);
        text_c(&F_BIG, x + w / 2, y + 28, n, cur || q ? GROUND : INK, c);
    }
}

/* ------------------------------------------------------------------ SHIFT + PATTERN key: the pattern, all 16 tracks
 * One lane per track, time to the right, bar lines faint, the notes in ink, the playhead running through; the current
 * track's lane on a soft band with its number. */
static uint8_t lane_bits[16][20];
static uint16_t lane_edits = 0xFFFF;
static uint32_t lane_sig;
static void lanes_build(void)                         /* only when the loop changed: each note-on paired with its off */
{
    uint32_t C = looper_cycle(&LOOP), W = 144, sig = LOOP.length;   /* the view spans the longest track */
    for (int t = 0; t < 16; t++) sig = sig * 31u + LOOP.tlen[t];
    if (lane_edits == LOOP.edits && lane_sig == sig) return;
    lane_edits = LOOP.edits; lane_sig = sig;
    memset(lane_bits, 0, sizeof lane_bits);
    for (int i = 0; i < LOOP.n; i++) {
        const loop_ev_t *e = &LOOP.ev[i];
        uint32_t L = looper_len_of(&LOOP, e->ch & 15);
        if (!looper_ev_visible(e) || !e->vel || e->pos >= L) continue;
        uint32_t end = e->pos + LOOP_PPQN / 4;
        for (int j = 1; j < 64 && j < LOOP.n; j++) {
            const loop_ev_t *f = &LOOP.ev[(i + j) % LOOP.n];
            if (f->ch == e->ch && f->note == e->note && !f->vel) { end = f->pos >= e->pos ? f->pos : f->pos + L; break; }
        }
        for (uint32_t base = 0; base < C; base += L) {   /* a shorter track goes round again and again */
            int x0 = (int)((base + e->pos) * W / C), x1 = (int)((base + end) * W / C);
            if (x1 <= x0) x1 = x0 + 1;
            for (int x = x0; x < x1 && x < x0 + (int)W; x++) lane_bits[e->ch & 15][(x % W) >> 3] |= (uint8_t)(1u << (x & 7));
        }
    }
}
static void pattern_view(void)
{
    char t[24]; snprintf(t, sizeof t, "pattern %d", U.pattern + 1);
    label(6, 10, t, SOFT, GROUND);
    int C = looper_cycle(&LOOP), bars = C / LOOP_BAR < 1 ? 1 : C / LOOP_BAR;   /* the longest track's bars */
    char b[16]; snprintf(b, sizeof b, "%d bar%s", bars, bars == 1 ? "" : "s");
    label_r(LCD_W - 6, 10, b, SOFT, GROUND);
    lanes_build();
    const int X = 14, W = 144, Y = 15, LH = 4;        /* 16 lanes of 3 px, 1 apart: y 15..78 */
    for (int bb = 0; bb <= bars; bb++) { int x = X + bb * W / bars; fill(x - 1, Y - 1, 1, 16 * LH + 1, FAINT); }   /* bar lines */
    for (int t2 = 0; t2 < 16; t2++) {
        int y = Y + t2 * LH;
        bool cur = t2 == U.track;
        if (cur) rbox(X - 13, y - 1, W + 13, LH + 1, 1, FAINT, GROUND);
        int L = looper_len_of(&LOOP, (uint8_t)t2);
        if (L < C) for (int r = L; r < C; r += L) fill(X + r * W / C - 1, y, 1, LH - 1, SOFT);   /* its own rounds */
        for (int x = 0; x < W; ) {                        /* the notes, as runs */
            if (!(lane_bits[t2][x >> 3] >> (x & 7) & 1)) { x++; continue; }
            int x0 = x;
            while (x < W && (lane_bits[t2][x >> 3] >> (x & 7) & 1)) x++;
            fill(X + x0, y, x - x0, LH - 1, INK);
        }
    }
    char n[4]; snprintf(n, sizeof n, "%d", U.track + 1);   /* the current track's number at its lane */
    int ty = Y + U.track * LH + 5; if (ty < Y + 7) ty = Y + 7; if (ty > LCD_H - 1) ty = LCD_H - 1;
    text(&F_SMALL, 2, ty, n, INK, FAINT);
    if (LOOP.playing) {
        int px = X + (int)((uint32_t)LOOP.pos * (uint32_t)W / (uint32_t)C);
        fill(px, Y - 1, 1, 16 * LH + 1, LOOP.recording ? RED : INK);
    }
}

/* ------------------------------------------------------------------ menu: one setting at a time */
static void menu_screen(void)
{
    const char *name; char val[24];
    menu_item(U.menu_sel, &name, val, sizeof val);
    label(6, 13, name, SOFT, GROUND);
    const font_t *f = fit(val, 136);
    if (f == &F_HUGE) f = &F_BIG;
    text(f, 6, 52, val, INK, GROUND);
    int n = menu_count();
    for (int i = 0; i < n; i++) {
        int y = 6 + i * (LCD_H - 12) / (n - 1);
        if (i == U.menu_sel) dot(LCD_W - 6, y, 2, INK, GROUND); else dot(LCD_W - 6, y, 1, FAINT, GROUND);
    }
}

/* ------------------------------------------------------------------ pages of 8, as the knobs sit */
typedef int (*item_fn)(int k, const char **name, char *value, int vlen, bool brief);
static void knob_cell(int k, const char *name, const char *v, bool on)
{
    int x = (k & 3) * 40 - ((k & 3) == 3 ? 2 : 0), y = 16 + (k >> 2) * 32, w = 40, h = 30;   /* the last column: 2 px in */
    const font_t *f = text_w(&F_MED, v) <= w - 7 ? &F_MED : &F_SMALL;
    if (on) {                                             /* the knob being turned: dark, and as wide as its value */
        int need = text_w(f, v) + 9;
        if (need > w - 2) { w = need + 2; if (x + w > LCD_W) x = LCD_W - w; }
        rbox(x + 1, y, w - 2, h, 4, INK, GROUND);
        label(x + 4, y + 11, name, GROUND, INK);
        text(f, x + 4, y + 27, v, GROUND, INK);
    } else {                                              /* the others: up to their own box (2 px from the next) */
        label(x + 4, y + 11, name, SOFT, GROUND);
        text_clip(f, x + 4, y + 27, v, x + w + 2 < LCD_W - 2 ? x + w + 2 : LCD_W - 2, INK, GROUND);
    }
}
static void knob_page(const char *title, item_fn item)
{
    label(6, 11, title, SOFT, GROUND);
    const char *name; char v[24];
    for (int k = 0; k < 8; k++) if (k != U.last_knob) {
        item(k, &name, v, sizeof v, false);
        if (text_w(&F_SMALL, v) > ((k & 3) == 3 ? 34 : 38)) item(k, &name, v, sizeof v, true);   /* too long: the short form */
        knob_cell(k, name, v, false);
    }
    if (U.last_knob >= 0 && U.last_knob < 8) { item(U.last_knob, &name, v, sizeof v, false); knob_cell(U.last_knob, name, v, true); }
}
static void setup_page(void)
{
    int base = U.bank_b ? 8 : 0;
    char t[28]; snprintf(t, sizeof t, "track channels  %d-%d", base + 1, base + 8);
    label(6, 11, t, SOFT, GROUND);
    for (int k = 0; k < 8; k++) {
        int tr = base + k, x = 2 + (k & 3) * 39, y = 16 + (k >> 2) * 32, w = 37, h = 30;
        bool on = tr == U.page_sel;
        if (on) rbox(x, y, w, h, 4, INK, GROUND);
        col_t bg = on ? INK : GROUND;
        char n[6], v[6]; snprintf(n, sizeof n, "T%d", tr + 1);
        uint8_t ch = S.track_ch[tr];
        if (ch < 16) snprintf(v, sizeof v, "%d", ch + 1); else snprintf(v, sizeof v, "off");
        label(x + 4, y + 11, n, on ? GROUND : SOFT, bg);
        text(&F_MED, x + 4, y + 27, v, on ? GROUND : INK, bg);
    }
}
/* ------------------------------------------------------------------ notifications: something happened
 * A dark card with soft corners over the middle of the screen: an icon, what happened, one detail. The key line and
 * the loop bar stay in view around it. It comes up from a few pixels below and leaves by itself. */
static void icon(int kind, int x, int y, col_t c, col_t bg)   /* 18 x 18 */
{
    const float w = 1.3f;
    switch (kind) {
    case NOTIFY_DONE: case NOTIFY_SAVED:
        stroke(x + 3, y + 9.5f, x + 7.5f, y + 14, w, c, bg); stroke(x + 7.5f, y + 14, x + 15, y + 4, w, c, bg); break;
    case NOTIFY_CLEARED:
        stroke(x + 4, y + 4, x + 14, y + 14, w, c, bg); stroke(x + 14, y + 4, x + 4, y + 14, w, c, bg); break;
    case NOTIFY_LOADED:
        stroke(x + 9, y + 2, x + 9, y + 11, w, c, bg); stroke(x + 5, y + 7.5f, x + 9, y + 11.5f, w, c, bg); stroke(x + 13, y + 7.5f, x + 9, y + 11.5f, w, c, bg);
        stroke(x + 3, y + 12, x + 3, y + 15, w, c, bg); stroke(x + 3, y + 15, x + 15, y + 15, w, c, bg); stroke(x + 15, y + 15, x + 15, y + 12, w, c, bg); break;
    case NOTIFY_COPIED:
        rbox(x + 1, y + 5, 11, 12, 2, c, bg); rbox(x + 3, y + 7, 7, 8, 1, bg, c);
        rbox(x + 6, y + 1, 11, 12, 2, c, bg); rbox(x + 8, y + 3, 7, 8, 1, bg, c); break;
    case NOTIFY_UNDO: case NOTIFY_REDO: {                           /* an arrow back (undo) or on (redo) with a hook */
        float m = kind == NOTIFY_UNDO ? 1 : -1, c0 = x + 9;           /* m mirrors it */
        float tip = c0 - m * 7, hook = c0 + m * 2;
        stroke(tip, y + 5, hook, y + 5, w, c, bg);                    /* the shaft */
        stroke(tip, y + 5, tip + m * 3.5f, y + 1.5f, w, c, bg); stroke(tip, y + 5, tip + m * 3.5f, y + 8.5f, w, c, bg);
        if (m > 0) arc(hook, y + 10, 5, 90, -90, w, c, bg); else arc(hook, y + 10, 5, 90, 270, w, c, bg);
        stroke(hook, y + 15, hook - m * 4, y + 15, w, c, bg);
        break; }
    case NOTIFY_NEW:
        stroke(x + 9, y + 1, x + 9, y + 17, w, c, bg); stroke(x + 1, y + 9, x + 17, y + 9, w, c, bg);
        stroke(x + 5, y + 5, x + 13, y + 13, 0.8f, c, bg); stroke(x + 13, y + 5, x + 5, y + 13, 0.8f, c, bg); break;
    default:                                                         /* a problem: ! in a ring */
        arc(x + 9, y + 9, 7.5f, 0, 360, 1.1f, c, bg);
        stroke(x + 9, y + 4.5f, x + 9, y + 10, w, c, bg); dot(x + 9, y + 13, 1, c, bg); break;
    }
}
static void notification(void)
{
    uint32_t age = g_ms - U.notify_since;
    int lift = age < 90 ? (int)(6 - age / 15) : 0;                   /* comes up from a few pixels below */
    int y = 25 + lift;
    rbox(4, y, LCD_W - 8, 40, 6, INK, GROUND);
    col_t light = mixc(INK, GROUND, 62, 100);
    icon(U.notify_kind, 13, y + 11, GROUND, INK);
    text_clip(&F_MED, 38, y + 20, U.notify_title, LCD_W - 7, GROUND, INK);   /* 115 px: "Track 16 cleared" fits */
    if (U.notify_detail[0]) text_clip(&F_SMALL, 38, y + 33, U.notify_detail, LCD_W - 7, light, INK);
}

/* ------------------------------------------------------------------ the screen */
static void screen(void)
{
    if (U.page == PAGE_SETUP) { setup_page(); return; }
    if (U.menu_open) { menu_screen(); return; }
    if (U.wheel_pick) { picker(); return; }
    if (U.arp_page) { knob_page(S.arp_on ? "ARP  ON" : "ARP  OFF", arp_page_item); return; }
    if (U.edit_page) { char t[24]; snprintf(t, sizeof t, "all tracks of P%d", U.pattern + 1); knob_page(t, edit_page_item); return; }
    if (U.gen_hold && (U.gen_used || g_ms - U.gen_since > 300)) {
        char t[16]; snprintf(t, sizeof t, "GENERATOR  T%d", U.track + 1);
        knob_page(t, gen_page_item); return;
    }
    bool pop = (int32_t)(U.pop_until - g_ms) > 0;
    if (pop && U.pop_kind == POP_FX) { fx_screen(U.pop_fx, U.pop_knob < 0); return; }
    if (U.pattern_view && !pop) { pattern_view(); return; }
    if (U.shift && !pop) { pattern_map(); return; }
    if (pop && U.pop_kind == POP_TRACK) popup_track();
    else if (pop) popup_value();
    else if (app_pad_held() || (int32_t)(U.chord_until - g_ms) > 0) popup_chord();
    else if ((int32_t)(U.note_until - g_ms) > 0) popup_note();
    else home();
    if (!usb_mounted()) dot(LCD_W - 4, 4, 2, INK, GROUND);   /* no USB host: a dot in the corner */
}
void ui_splash(const char *line, bool problem)       /* power on: the name, and the build (or what is wrong) */
{
    fill(0, 0, LCD_W, LCD_H, GROUND);
    text_c(&F_BIG, LCD_W / 2, 38, "DoggedUp", INK, GROUND);
    text_c(&F_SMALL, LCD_W / 2, 54, "MPK mini IV", SOFT, GROUND);
    text_c(&F_SMALL, LCD_W / 2, 72, line, problem ? RED : SOFT, GROUND);
}
void ui_draw(void)
{
    fill(0, 0, LCD_W, LCD_H, GROUND);
    screen();
    if ((int32_t)(U.notify_until - g_ms) > 0) notification();   /* over whatever is on the screen */
}
