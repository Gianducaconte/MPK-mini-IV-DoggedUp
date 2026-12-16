/* MPK mini IV DoggedUp: TE1 finder, the first bring-up test.
 *
 * Question: which TE1 header pin (2 = PA13, 4 = PA14) feeds which rear jack, without opening the case.
 * Every 3 s it swaps: one pin blinks at 4 Hz (push-pull 3.3 V), the other is an input with no pull.
 *  - LED jack tester in the OUTPUT jack: it blinks brightly only while the screen names the pin behind that jack
 *    (1.2 k in series). In the input jack it stays dark or very dim (10 k in series).
 *  - The button LED of the blinking pin blinks with it: SHIFT for pin 2, LOOP for pin 4.
 *  - Patch cable output -> input: the idle pin follows the blinking one. "ECHO" counts the half-periods where it did:
 *    all of them = the two jacks are linked through the cable; about half = no link.
 * Driving a pin into the clock-in network costs under 0.4 mA, so this is safe whichever way the wires went. */
#include "board.h"
#include "gfx.h"
#include "te1test.h"
#include "usb.h"
#include <stdio.h>

#define HALF_MS   125                     /* 4 Hz blink */
#define PHASE_HALF 24                     /* 24 half-periods = 3 s per pin */

static volatile bool running;
static volatile uint8_t phase;            /* the pin being driven: TE1_PIN2 or TE1_PIN4 */
static volatile bool level;
static volatile uint16_t cur_match, cur_total;
static volatile uint16_t last_match[2], last_total[2];
static uint32_t t_ms;
static uint8_t halves;

static int led_of(int pin) { return pin == TE1_PIN2 ? GLED_SHIFT : GLED_LOOP; }

static void drive(int pin, bool v)
{
    te1_drive(pin, v);
    gled_drive(led_of(pin), v);
}

void te1test_start(void)
{
    te1_input(TE1_PIN4);
    gled_release(led_of(TE1_PIN4));
    phase = TE1_PIN2;
    level = true;
    drive(phase, level);
    running = true;
}

/* SysTick, 1 kHz */
void board_tick_1ms(void)
{
    if (!running || ++t_ms < HALF_MS) return;
    t_ms = 0;
    int other = phase ^ 1;
    cur_total++;
    if (te1_read(other) == level) cur_match++;   /* the idle pin has had 125 ms to settle */
    if (++halves < PHASE_HALF) {
        level = !level;
        drive(phase, level);
        return;
    }
    halves = 0;                                   /* swap pins */
    last_match[phase] = cur_match;
    last_total[phase] = cur_total;
    cur_match = cur_total = 0;
    te1_input(phase);
    gled_release(led_of(phase));
    phase = (uint8_t)other;
    level = true;
    drive(phase, level);
}

static void echo_text(char *s, int n, unsigned m, unsigned t)
{
    snprintf(s, (size_t)n, "ECHO %u/%u", m, t);
}

void te1test_draw(void)
{
    static const uint16_t BG = RGB(0, 0, 0);
    const bool p2 = phase == TE1_PIN2;
    const uint16_t col = p2 ? RGB(255, 150, 0) : RGB(0, 200, 255);
    char s[32];
    gfx_clear(BG);
    gfx_text_center(2, p2 ? "TE1 PIN 2" : "TE1 PIN 4", 2, col);
    gfx_text(141, 1, "USB", 1, usb_mounted() ? RGB(0, 230, 80) : RGB(255, 60, 60));   /* green = MIDI port up */
    gfx_text_center(21, p2 ? "PA13 BLINKS" : "PA14 BLINKS", 2, RGB(255, 255, 255));
    unsigned m = cur_match, t = cur_total;
    echo_text(s, sizeof s, m, t);
    bool linked = t >= 4 && m == t;
    gfx_text_center(40, s, 2, linked ? RGB(0, 230, 80) : RGB(140, 140, 140));
    gfx_text_center(59, p2 ? "BUTTON LED: SHIFT" : "BUTTON LED: LOOP", 1, col);
    int other = p2 ? TE1_PIN4 : TE1_PIN2;
    if (last_total[other]) {
        snprintf(s, sizeof s, "PIN %d BEFORE: %u/%u", other == TE1_PIN2 ? 2 : 4, last_match[other], last_total[other]);
        gfx_text_center(70, s, 1, RGB(140, 140, 140));
    }
}
