/* MPK mini IV DoggedUp: build 0.03, the controls test. Every control shows up on screen and plays plain MIDI:
 * keys on channel 1 (OCT - / + shift them), pads on channel 10 (notes 36-43, BANK B 44-51, pressure = poly
 * aftertouch), knobs CC 70-77, pitch bend, mod wheel CC 1, pedal CC 64. Button LEDs light while held; TAP sends a
 * 5 ms pulse on the TE1 clock out; the bottom line counts pulses on the TE1 clock in. */
#include "testpage.h"
#include "board.h"
#include "gfx.h"
#include "midi.h"
#include "usb.h"
#include <stdio.h>
#include <string.h>

static int8_t octave;
static bool bank_b;
static uint8_t cc[8] = { 64, 64, 64, 64, 64, 64, 64, 64 };
static int32_t enc_total;
static char log_[3][24];
static bool dirty = true;
static uint32_t last_edges;

static const char *const NOTE[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void logf_(const char *fmt, ...)
{
    memmove(log_[1], log_[0], sizeof log_[0] * 2);
    va_list ap; va_start(ap, fmt); vsnprintf(log_[0], sizeof log_[0], fmt, ap); va_end(ap);
    dirty = true;
}

static void pads_idle(void)
{
    for (int p = 0; p < 8; p++) {
        if (bank_b) pad_rgb(p, 0, 1, 5); else pad_rgb(p, 5, 1, 0);
    }
    led_set(BTN_LEDS[BTN_BANK][0], bank_b ? 0 : 6);
    led_set(BTN_LEDS[BTN_BANK][1], bank_b ? 6 : 0);
}

void testpage_init(void)
{
    for (int b = 0; b < BTN_COUNT; b++) if (b != BTN_BANK && BTN_LEDS[b][0] != NO_LED) led_set(BTN_LEDS[b][0], 3);
    pads_idle();
    logf_("touch anything");
}

void testpage_event(const input_ev_t *e)
{
    int note;
    switch (e->type) {
    case EV_KEY_ON:
        note = 48 + octave * 12 + e->a;
        if (note >= 0 && note < 128) midi_out(0x90, (uint8_t)note, e->b);
        logf_("KEY %s%d V%d", NOTE[note % 12], note / 12 - 1, e->b);
        break;
    case EV_KEY_OFF:
        note = 48 + octave * 12 + e->a;
        if (note >= 0 && note < 128) midi_out(0x80, (uint8_t)note, 0);
        break;
    case EV_PAD_ON:
        midi_out(0x99, (uint8_t)(36 + e->a + (bank_b ? 8 : 0)), e->b);
        if (bank_b) pad_rgb(e->a, 0, 12, LED_MAX); else pad_rgb(e->a, LED_MAX, 12, 0);
        logf_("PAD %d%s V%d", e->a + 1 + (bank_b ? 8 : 0), bank_b ? "B" : "", e->b);
        break;
    case EV_PAD_OFF:
        midi_out(0x89, (uint8_t)(36 + e->a + (bank_b ? 8 : 0)), 0);
        pads_idle();
        break;
    case EV_PAD_PRESSURE:
        midi_out(0xA9, (uint8_t)(36 + e->a + (bank_b ? 8 : 0)), e->b);
        snprintf(log_[0], sizeof log_[0], "PAD %d P%d", e->a + 1 + (bank_b ? 8 : 0), e->b);
        dirty = true;
        break;
    case EV_KNOB: {
        int v = cc[e->a] + e->d;
        cc[e->a] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        midi_out(0xB0, (uint8_t)(70 + e->a), cc[e->a]);
        logf_("K%d %d", e->a + 1, cc[e->a]);
        break;
    }
    case EV_ENC:
        enc_total += e->d;
        logf_("ENCODER %+ld", (long)enc_total);
        break;
    case EV_PITCH:
        midi_out(0xE0, (uint8_t)((e->d + 8192) & 0x7F), (uint8_t)((e->d + 8192) >> 7));
        logf_("PITCH %+d", e->d);
        break;
    case EV_MOD:
        midi_out(0xB0, 1, e->b);
        logf_("MOD %d", e->b);
        break;
    case EV_PEDAL:
        midi_out(0xB0, 64, e->b ? 127 : 0);
        logf_("PEDAL %s", e->b ? "DOWN" : "UP");
        break;
    case EV_BTN_DOWN:
        if (BTN_LEDS[e->a][0] != NO_LED && e->a != BTN_BANK) led_set(BTN_LEDS[e->a][0], LED_MAX);
        if (e->a == BTN_OCT_DOWN && octave > -3) octave--;
        if (e->a == BTN_OCT_UP && octave < 3) octave++;
        if (e->a == BTN_BANK) { bank_b = !bank_b; pads_idle(); }
        if (e->a == BTN_TAP) te1_pulse(5);
        logf_("%s", BTN_NAMES[e->a]);
        break;
    case EV_BTN_UP:
        if (BTN_LEDS[e->a][0] != NO_LED && e->a != BTN_BANK) led_set(BTN_LEDS[e->a][0], 3);
        break;
    case EV_BTN_LONG:
        logf_("%s long", BTN_NAMES[e->a]);
        break;
    }
}

bool testpage_draw(void)
{
    uint32_t edges = te1_in_edges();
    if (edges != last_edges) { last_edges = edges; dirty = true; }
    static bool usb_was;
    if (usb_mounted() != usb_was) { usb_was = usb_mounted(); dirty = true; }
    if (!dirty) return false;
    dirty = false;
    gfx_clear(RGB(0, 0, 0));
    gfx_text(2, 2, "CONTROLS TEST 0.04", 1, RGB(140, 140, 140));
    gfx_text(141, 2, "USB", 1, usb_mounted() ? RGB(0, 230, 80) : RGB(255, 60, 60));
    int s = gfx_text_width(log_[0], 2) <= LCD_W - 4 ? 2 : 1;
    gfx_text_center(s == 2 ? 18 : 22, log_[0], s, RGB(255, 255, 255));
    gfx_text_center(40, log_[1], 1, RGB(170, 170, 170));
    gfx_text_center(51, log_[2], 1, RGB(110, 110, 110));
    char b[40];
    snprintf(b, sizeof b, "OCT %+d  BANK %c  CLK IN %lu", octave, bank_b ? 'B' : 'A', (unsigned long)edges);
    gfx_text_center(69, b, 1, RGB(255, 150, 0));
    return true;
}
