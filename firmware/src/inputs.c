/* MPK mini IV DoggedUp: input decoding. Same algorithms as the mk3 firmware (OPENMPK3 inputs.c), with the IV's
 * key layout, velocity breakpoints, pad thresholds and wheel calibration (open-mpk4 hardware map sections 3-5). */
#include "inputs.h"
#include "board.h"
#include <stdlib.h>

const char *const BTN_NAMES[BTN_COUNT] = {
    "OCT -", "OCT +", "ARP", "LATCH", "NOTE REPEAT", "TAP TEMPO", NULL, NULL,
    "BANK A/B", "-", "+", "SHIFT", "PLUGIN/DAW", "UNDO", "ENCODER", NULL,
    "LOOP", "STOP/PLAY", "RECORD", "OVERDUB (+)", NULL, NULL, NULL, NULL };

/* ---------------- event queue */
#define EVQ 64
static input_ev_t evq[EVQ];
static uint8_t evh, evt;
static void emit(ev_type_t t, uint8_t a, uint8_t b, int16_t d)
{
    uint8_t n = (uint8_t)((evh + 1) % EVQ);
    if (n == evt) return;
    evq[evh] = (input_ev_t){ t, a, b, d };
    evh = n;
}
bool inputs_pop(input_ev_t *e) { if (evt == evh) return false; *e = evq[evt]; evt = (uint8_t)((evt + 1) % EVQ); return true; }

/* ---------------- keys: two contacts per key; velocity from the time between them (20 us ticks).
 * Breakpoints from the stock firmware's "Norm" curve: 2.8 ms = full velocity, 8 ms = 96, 20 ms = 64, 96 ms = 8.
 * Black keys travel less before the second contact: stock scales their times by 0.9, so do we. */
static struct { uint32_t t1; uint8_t first; bool down; uint8_t closed; } keys[25];   /* closed: bit0 even line, bit1 odd */
static const uint16_t VT[] = {  28,  80, 200, 960 };   /* 0.1 ms */
static const uint8_t  VV[] = { 127,  96,  64,   8 };
#define BLACK_KEYS 0x054Au                                  /* by semitone: C# D# F# G# A# */
static uint8_t key_velocity(int key, uint32_t dt)
{
    uint32_t t = dt / 5;                                    /* 20 us ticks -> 0.1 ms */
    if (BLACK_KEYS >> (key % 12) & 1) t = t * 10 / 9;
    if (t <= VT[0]) return VV[0];
    for (unsigned i = 1; i < sizeof VT / sizeof VT[0]; i++)
        if (t <= VT[i]) return (uint8_t)(VV[i - 1] - (int)(t - VT[i - 1]) * (VV[i - 1] - VV[i]) / (VT[i] - VT[i - 1]));
    return VV[sizeof VV - 1];
}

/* ---------------- buttons */
static struct { bool closed, reported, longed; uint32_t t; } btn[BTN_COUNT];
bool button_held(int b) { return b >= 0 && b < BTN_COUNT && btn[b].reported; }

static void handle_matrix(const mx_event_t *e)
{
    for (int bit = 0; bit < 8; bit++) {
        if (!(e->changed >> bit & 1)) continue;
        bool closed = e->bits >> bit & 1;
        if (e->line >= 8) {
            int b = (e->line - 8) * 8 + bit;
            if (b >= BTN_COUNT || !BTN_NAMES[b]) continue;
            if (closed) { btn[b].closed = true; btn[b].t = g_ms; }
            else {
                if (btn[b].reported) emit(EV_BTN_UP, (uint8_t)b, !btn[b].longed, 0);
                btn[b].closed = btn[b].reported = btn[b].longed = false;
            }
            continue;
        }
        int key = 27 - ((e->line >> 1) * 8 + bit);
        if (key < 0 || key > 24) continue;
        uint8_t c = (uint8_t)(1u << (e->line & 1)), other = (uint8_t)(c ^ 3);
        if (closed) {
            keys[key].closed |= c;
            if (!(keys[key].closed & other)) { keys[key].t1 = e->ts; keys[key].first = c; }   /* first contact */
            else if (!keys[key].down && keys[key].first == other) {                       /* second: note on */
                keys[key].down = true;
                emit(EV_KEY_ON, (uint8_t)key, key_velocity(key, e->ts - keys[key].t1), 0);
            }
        } else {
            keys[key].closed &= (uint8_t)~c;
            if (keys[key].down && keys[key].closed == 0) { keys[key].down = false; emit(EV_KEY_OFF, (uint8_t)key, 0, 0); }
            if (keys[key].closed == 0) keys[key].first = 0;
        }
    }
}

static void poll_buttons(void)
{
    for (int b = 0; b < BTN_COUNT; b++) {
        if (!btn[b].closed) continue;
        uint32_t held = g_ms - btn[b].t;
        if (!btn[b].reported && held >= 8) { btn[b].reported = true; emit(EV_BTN_DOWN, (uint8_t)b, 0, 0); }
        if (btn[b].reported && !btn[b].longed && held >= 600) { btn[b].longed = true; emit(EV_BTN_LONG, (uint8_t)b, 0, 0); }
    }
}

/* ---------------- pads (FSR), 12-bit: stock triggers at 209 and releases at 62 on a 10-bit scale */
#define PAD_ON_TH  836
#define PAD_OFF_TH 248
static struct { uint8_t st; uint16_t peak; uint32_t t; uint8_t last_p, vel; } pads[8];   /* st: 0 idle, 1 peak, 2 on, 3 ghost */

static uint8_t pad_curve(uint32_t lin)   /* 1..127: gentle start, then steeper */
{
    uint32_t v = lin * lin / 127 + lin;
    v = v * 127 / 254;
    return (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
}
static uint8_t pad_scale(uint16_t raw)
{
    int v = ((int)raw - PAD_ON_TH) * 127 / (4000 - PAD_ON_TH);
    return pad_curve((uint32_t)(v < 1 ? 1 : v > 127 ? 127 : v));
}
/* Aftertouch: linear from just above the release threshold, so normal holding pressure already counts
 * (build 0.03 measured it from the hit threshold and never sent any). */
#define PRESS_LO (PAD_OFF_TH + 150)
#define PRESS_HI 3600
static uint8_t pad_pressure(uint16_t raw)
{
    if (raw <= PRESS_LO) return 0;
    int v = ((int)raw - PRESS_LO) * 127 / (PRESS_HI - PRESS_LO);
    return (uint8_t)(v > 127 ? 127 : v);
}
/* Crosstalk: a hard hit shakes the neighbouring pads, which then trigger weakly at the same instant (seen on the unit:
 * velocity 1, 14, 26 next to hits of 78-127). A weak hit is dropped when another pad hits at least 3x harder within
 * 10 ms. Two real hits together (both strong) are kept. */
#define XT_WEAK 40
#define XT_MS   10
static bool pad_is_ghost(int p, uint8_t v)
{
    if (v >= XT_WEAK) return false;
    for (int q = 0; q < 8; q++) {
        if (q == p) continue;
        uint8_t vq = pads[q].st == 1 ? pad_scale(pads[q].peak)
                   : (pads[q].st == 2 && g_ms - pads[q].t < XT_MS) ? pads[q].vel : 0;
        if (vq >= 3 * v) return true;
    }
    return false;
}
static void poll_pads(void)
{
    for (int p = 0; p < 8; p++) {
        uint16_t r = pad_raw(p);
        switch (pads[p].st) {
        case 0:
            if (r >= PAD_ON_TH) { pads[p].st = 1; pads[p].peak = r; pads[p].t = g_ms; }
            break;
        case 1:                                             /* follow the peak for a few ms: the velocity */
            if (r > pads[p].peak) pads[p].peak = r;
            if (g_ms - pads[p].t >= 6 || r < PAD_OFF_TH) {
                uint8_t v = pad_scale(pads[p].peak);
                pads[p].t = g_ms; pads[p].last_p = 0;
                if (pad_is_ghost(p, v)) { pads[p].st = 3; break; }
                pads[p].vel = v;
                pads[p].st = 2;
                emit(EV_PAD_ON, (uint8_t)p, v, 0);
            }
            break;
        case 2:
            if (r < PAD_OFF_TH && g_ms - pads[p].t >= 20) {
                if (pads[p].last_p) emit(EV_PAD_PRESSURE, (uint8_t)p, 0, 0);
                emit(EV_PAD_OFF, (uint8_t)p, 0, 0);
                pads[p].st = 0;
            } else if (g_ms - pads[p].t >= 120 && (g_ms & 7) == 0) {
                uint8_t pr = pad_pressure(r);
                if (abs(pr - pads[p].last_p) > 2 || (pr == 0 && pads[p].last_p)) { pads[p].last_p = pr; emit(EV_PAD_PRESSURE, (uint8_t)p, pr, 0); }
            }
            break;
        case 3:                                             /* a dropped crosstalk hit: wait for it to let go */
            if (r < PAD_OFF_TH && g_ms - pads[p].t >= 20) pads[p].st = 0;
            break;
        }
    }
}

/* ---------------- knobs: endless pots with two wipers 90 degrees apart (same decode as stock and the mk3) */
static struct { uint16_t a, b; uint32_t t_move; bool init; } kn[8];
static void poll_knobs(void)
{
    for (int k = 0; k < 8; k++) {
        int a = knob_a(k), b = knob_b(k);
        if (!kn[k].init) { kn[k].a = (uint16_t)a; kn[k].b = (uint16_t)b; kn[k].init = true; continue; }
        int d;
        if (a >= 0xE66)      d = ((int)kn[k].b - b) * 180 / 4095;
        else if (a < 0x19A)  d = (b - (int)kn[k].b) * 180 / 4095;
        else if (b >= 0x801) d = (a - (int)kn[k].a) * 180 / 4095;
        else                 d = ((int)kn[k].a - a) * 180 / 4095;
        bool idle = g_ms - kn[k].t_move > 200;
        int th = idle ? 6 : 2;
        if (d >= th || d <= -th) {
            if (idle) d = d > 0 ? 2 : -2;
            kn[k].a = (uint16_t)a; kn[k].b = (uint16_t)b; kn[k].t_move = g_ms;
            emit(EV_KNOB, (uint8_t)k, 0, (int16_t)(d / 2));
        }
    }
}

/* ---------------- wheels: factory calibration from the settings page (kept by every update) */
static uint16_t cal16(int off) { return (uint16_t)(SETTINGS_PAGE[off] | (SETTINGS_PAGE[off + 1] << 8)); }
static uint16_t wmin[2] = { 0x0514, 0x0514 }, wmax[2] = { 0x0C17, 0x0C17 }, wctr[2] = { 0x0800, 0x0800 };
static int16_t pitch_last;
static int mod_last = -1, mod_raw_last;
static void poll_wheels(void)
{
    for (int w = 0; w < 2; w++) {                           /* widen the range if the wheel goes further */
        int r = wheel_raw(w);
        if (r > wmax[w] + 120) wmax[w] = (uint16_t)(r - 60);
        if (r < wmin[w] - 120 && r > 120) wmin[w] = (uint16_t)(r + 60);
    }
    int r = wheel_raw(WHEEL_PITCH), c = wctr[0], v;
    if (r > c + 300)      v = (r - c - 300) * 8191 / (wmax[0] - c - 300);
    else if (r < c - 300) v = -(c - 300 - r) * 8192 / (c - 300 - wmin[0]);
    else v = 0;
    if (v > 8191) v = 8191;
    if (v < -8192) v = -8192;
    if (abs(v - pitch_last) >= 64 || (v == 0 && pitch_last != 0)) { pitch_last = (int16_t)v; emit(EV_PITCH, 0, 0, (int16_t)v); }

    r = wheel_raw(WHEEL_MOD);
    int m = (r - wmin[1]) * 127 / (wmax[1] - wmin[1]);
    if (m < 0) m = 0;
    if (m > 127) m = 127;
    if (m != mod_last && abs(r - mod_raw_last) > 12) { mod_last = m; mod_raw_last = r; emit(EV_MOD, 0, (uint8_t)m, 0); }
}

/* ---------------- encoder */
static int32_t enc_last;
static void poll_encoder(void)
{
    int32_t c = enc_count();
    if (c != enc_last) { emit(EV_ENC, 0, 0, (int16_t)(c - enc_last)); enc_last = c; }
}

/* ---------------- pedal: whatever it reads at power-up counts as "up", so either pedal polarity works */
static bool ped_up_level, ped;
static uint32_t ped_t;
static void poll_pedal(void)
{
    bool d = pedal_level() != ped_up_level;
    if (d != ped && g_ms - ped_t > 20) { ped = d; ped_t = g_ms; emit(EV_PEDAL, 0, d, 0); }
}

void inputs_init(void)
{
    uint16_t pmax = cal16(0x20), pmin = cal16(0x22), pc = cal16(0x24), mc = cal16(0x26), mmax = cal16(0x28), mmin = cal16(0x2A);
    if (pmin < pc && pc < pmax && pmax < 4096) { wmin[0] = pmin; wmax[0] = pmax; wctr[0] = pc; }
    if (mmin < mmax && mmax < 4096) { wmin[1] = mmin; wmax[1] = mmax; wctr[1] = mc; }
    ped_up_level = pedal_level();
    enc_last = enc_count();
}

void inputs_poll(void)
{
    mx_event_t e;
    while (matrix_pop(&e)) handle_matrix(&e);
    poll_buttons();
    poll_encoder();
    static uint32_t last;
    if (g_ms != last) {                                     /* analog at 1 kHz */
        last = g_ms;
        poll_pads();
        poll_knobs();
        poll_pedal();
        if ((g_ms & 3) == 0) poll_wheels();
    }
}
