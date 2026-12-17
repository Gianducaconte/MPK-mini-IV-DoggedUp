/* MPK mini IV DoggedUp: board support. Pin map: open-mpk4 docs/hardware/hardware-map.md (MIT, static analysis of the
 * stock firmware, confirmed on units); TE1 from our own bench log. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

extern volatile uint32_t g_ms;       /* milliseconds, SysTick 1 kHz */
extern volatile uint32_t g_ticks;    /* 20 us ticks, TMR3 50 kHz: matrix, encoder, ADC, LEDs, DIN, TE1 */
extern bool g_cyc_ok;                /* the CPU cycle counter runs: g_ms and g_ticks count real time (clock.c) */
extern uint32_t g_reset_flags;       /* CRM ctrlsts as found at reset (startup.c clears the flags) */
bool clock_init(void);               /* 216 MHz from the 12 MHz crystal; false = crystal did not start (HICK) */
void delay_ms(uint32_t ms);
void board_init(void);               /* everything below, then starts the 50 kHz tick */

/* ---- key/button matrix: drive PC0-7, PF6, PF7, PD2 (active low), sense PC8-15. One line per tick (220 us scan). */
#define MX_LINES 11
typedef struct { uint8_t line, bits, changed; uint32_t ts; } mx_event_t;   /* bits: 1 = closed; ts in ticks */
bool matrix_pop(mx_event_t *e);

/* ---- analog: ADC1 IN0-5 (PA0-PA5) x mux 0-7 (PB0-PB2), 12 bit, one mux position per 100 us ---- */
uint16_t knob_a(int k);              /* k = 0..7 = K1..K8 */
uint16_t knob_b(int k);
uint16_t pad_raw(int p);             /* p = 0..7 = pad 1..8 (1-4 bottom row, 5-8 top row) */
enum { WHEEL_PITCH = 0, WHEEL_MOD = 1 };
uint16_t wheel_raw(int w);
bool     pedal_level(void);          /* PA7, pull-up: true = open circuit */

/* ---- push encoder PF4/PF5: one count per detent ---- */
int32_t enc_count(void);

/* ---- LEDs: 40-bit shift chain on SPI1 (0 = on) + SHIFT on PB9 + LOOP on PB7, 0..LED_MAX ---- */
enum { LED_CHAIN_BITS = 40, LED_SHIFT = 40, LED_LOOP = 41, LED_COUNT = 42, LED_MAX = 32, NO_LED = 0xFF };
void led_set(int n, uint8_t level);
extern const uint8_t PAD_LEDS[8][3];     /* per pad: red, green, blue chain bits */
extern const uint8_t BTN_LEDS[24][2];    /* per button index: LED (and the second colour of BANK, PLUGIN/DAW) */
void pad_rgb(int p, uint8_t r, uint8_t g, uint8_t b);

/* ---- DIN MIDI out: USART1 TX PB6, 31250 baud, sent byte by byte from the tick ---- */
bool din_write(const uint8_t *b, int n);  /* whole message or nothing */

/* ---- TE1 (mod on our unit): pin 2 = PA13 = clock OUT, pin 4 = PA14 = clock IN (bench 2026-12-16) ---- */
void te1_pulse(uint16_t ms);              /* clock-out pulse, 3.3 V */
uint32_t te1_in_edges(void);              /* rising edges seen on clock in (>= 1 ms apart) */
bool te1_pop(uint32_t *ts);               /* next clock-in edge: its time stamp in 20 us ticks */
bool te1_in_level(void);

/* ---- LCD: ST7735S-class 160 x 80, RGB565 big-endian, SPI2, blocking writes ---- */
#define LCD_W 160
#define LCD_H 80
extern uint16_t lcd_fb[LCD_H][LCD_W];   /* pixels already byte-swapped for the panel: use RGB() */
#define RGB(r, g, b) ((uint16_t)(((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)) >> 8 | \
                                 ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)) << 8))
void lcd_init(void);
void lcd_flush(void);                   /* starts sending the frame by DMA (about 15 ms); ignored while busy */
bool lcd_busy(void);                    /* true while a frame is going out: don't draw into lcd_fb then */

/* ---- settings page 0x0803F800 (read only): wheel calibration written at the factory ---- */
#define SETTINGS_PAGE ((const volatile uint8_t *)0x0803F800)
