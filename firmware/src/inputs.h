/* MPK mini IV DoggedUp: input decoding (keys with velocity, pads, knobs, wheels, encoder, buttons, pedal). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* button index = matrix position (line - 8) * 8 + sense bit; the gaps are unused positions */
enum {
    BTN_OCT_DOWN = 0, BTN_OCT_UP = 1, BTN_ARP = 2, BTN_LATCH = 3, BTN_NOTE_REPEAT = 4, BTN_TAP = 5,
    BTN_BANK = 8, BTN_MINUS = 9, BTN_PLUS = 10, BTN_SHIFT = 11, BTN_PLUGIN = 12, BTN_UNDO = 13, BTN_ENC = 14,
    BTN_LOOP = 16, BTN_PLAY = 17, BTN_RECORD = 18, BTN_OVERDUB = 19,
    BTN_COUNT = 24
};
extern const char *const BTN_NAMES[BTN_COUNT];   /* NULL for unused positions */

typedef enum {
    EV_KEY_ON, EV_KEY_OFF,          /* a = key 0..24 (0 = lowest C), b = velocity */
    EV_PAD_ON, EV_PAD_OFF, EV_PAD_PRESSURE,   /* a = pad 0..7, b = velocity / pressure */
    EV_BTN_DOWN, EV_BTN_UP, EV_BTN_LONG,      /* a = button index, b = 1 if it was a short press (UP only) */
    EV_KNOB,                        /* a = knob 0..7, d = signed steps */
    EV_ENC,                         /* d = detents */
    EV_PITCH,                       /* d = -8192..8191 */
    EV_MOD,                         /* b = 0..127 */
    EV_PEDAL                        /* b = 1 down / 0 up */
} ev_type_t;

typedef struct { ev_type_t type; uint8_t a, b; int16_t d; } input_ev_t;

void inputs_init(void);
void inputs_poll(void);             /* every main-loop pass */
bool inputs_pop(input_ev_t *e);
bool button_held(int b);
