/* MPK mini IV DoggedUp: board layer. Every control and output of the IV, driven by registers.
 * Pins, mux tables, LED bits and timings: open-mpk4 docs/hardware/hardware-map.md (static analysis of Akai's v1.41,
 * confirmed on units); TE1 roles from our bench log (clock out on pin 2 / PA13, clock in on pin 4 / PA14). */
#include "at32f402_405.h"
#include "board.h"

volatile uint32_t g_ticks;

/* ------------------------------------------------------------------ GPIO helpers */
enum { MODE_IN = 0, MODE_OUT = 1, MODE_AF = 2, MODE_ANALOG = 3 };
enum { PULL_NONE = 0, PULL_UP = 1, PULL_DOWN = 2 };

static void pin_mode(gpio_type *g, int pin, int mode, int pull)
{
    uint32_t s = (uint32_t)pin * 2;
    g->pull = (g->pull & ~(3u << s)) | ((uint32_t)pull << s);
    g->omode &= ~(1u << pin);                                    /* push-pull */
    g->odrvr = (g->odrvr & ~(3u << s)) | (2u << s);              /* moderate drive */
    g->cfgr = (g->cfgr & ~(3u << s)) | ((uint32_t)mode << s);
}
static void pin_af(gpio_type *g, int pin, uint32_t af, int pull)
{
    volatile uint32_t *mux = pin < 8 ? &g->muxl : &g->muxh;
    uint32_t s = (uint32_t)(pin & 7) * 4;
    *mux = (*mux & ~(0xFu << s)) | (af << s);
    pin_mode(g, pin, MODE_AF, pull);
}
#define HI(g, p) ((g)->scr = 1u << (p))
#define LO(g, p) ((g)->clr = 1u << (p))
static inline void pin_set(gpio_type *g, int pin, bool v) { if (v) HI(g, pin); else LO(g, pin); }

/* ------------------------------------------------------------------ key/button matrix
 * Each tick reads the sense lines of the line driven low on the previous tick (20 us to settle), queues any change with
 * its tick time stamp (key velocity comes from those), then drives the next line low. 11 lines = 220 us per scan. */
#define MXQ 64
static mx_event_t mxq[MXQ];
static volatile uint8_t mx_head, mx_tail;
static uint8_t mx_state[MX_LINES], mx_line;
static gpio_type *const MX_G[MX_LINES] = { GPIOC, GPIOC, GPIOC, GPIOC, GPIOC, GPIOC, GPIOC, GPIOC, GPIOF, GPIOF, GPIOD };
static const uint8_t MX_P[MX_LINES] = { 0, 1, 2, 3, 4, 5, 6, 7, 6, 7, 2 };

bool matrix_pop(mx_event_t *e)
{
    if (mx_tail == mx_head) return false;
    *e = mxq[mx_tail];
    mx_tail = (uint8_t)((mx_tail + 1) % MXQ);
    return true;
}
static inline void mx_all_high(void) { GPIOC->scr = 0x00FF; GPIOF->scr = (1u << 6) | (1u << 7); GPIOD->scr = 1u << 2; }
static inline void matrix_step(void)
{
    uint8_t bits = (uint8_t)~(GPIOC->idt >> 8);                  /* active low: 1 = closed */
    uint8_t ch = bits ^ mx_state[mx_line];
    if (ch) {
        mx_state[mx_line] = bits;
        uint8_t nh = (uint8_t)((mx_head + 1) % MXQ);
        if (nh != mx_tail) { mxq[mx_head] = (mx_event_t){ mx_line, bits, ch, g_ticks }; mx_head = nh; }
    }
    mx_all_high();
    mx_line = (uint8_t)((mx_line + 1) % MX_LINES);
    LO(MX_G[mx_line], MX_P[mx_line]);
}
static void matrix_init(void)
{
    mx_all_high();
    for (int i = 0; i < MX_LINES; i++) pin_mode(MX_G[i], MX_P[i], MODE_OUT, PULL_UP);
    for (int p = 8; p < 16; p++) pin_mode(GPIOC, p, MODE_IN, PULL_NONE);   /* the board has the pull-ups */
    LO(MX_G[0], MX_P[0]);
}

/* ------------------------------------------------------------------ analog: ADC1 IN0-5 + mux address on PB0-PB2
 * One 6-channel scan per mux position, by DMA, one position per 100 us block (five ticks):
 *   tick 0: the previous scan is done (it takes about 56 us): store it, move the mux
 *   tick 1: start the next scan. The 20 us gap lets the mux output settle: without it a hard pad hit shows up as a
 *           ghost on the next pad of the same line (open-mpk4 hardware map, section 4). */
static volatile uint16_t adc_dma[6];
static volatile uint16_t adc_val[6][8];
static uint8_t mux_addr;
static bool adc_armed;
static const uint8_t KNOB_A_MUX[8] = { 1, 4, 7, 0, 2, 6, 5, 3 };   /* K1..K8 wiper A on PA2 (stock table) */
static const uint8_t KNOB_B_MUX[8] = { 5, 3, 2, 4, 7, 0, 1, 6 };   /* wiper B on PA3 */
static const uint8_t PAD_SLOT[8]   = { 3, 2, 4, 0, 1, 6, 5, 7 };   /* slot >> 2: PA0 / PA1, slot & 3: mux */

uint16_t knob_a(int k)  { return adc_val[2][KNOB_A_MUX[k & 7]]; }
uint16_t knob_b(int k)  { return adc_val[3][KNOB_B_MUX[k & 7]]; }
uint16_t pad_raw(int p) { uint8_t s = PAD_SLOT[p & 7]; return adc_val[s >> 2][s & 3]; }
uint16_t wheel_raw(int w) { return adc_val[w == WHEEL_PITCH ? 4 : 5][0]; }
bool pedal_level(void) { return (GPIOA->idt >> 7) & 1u; }

static inline void adc_start_block(void)
{
    DMA1_CHANNEL2->ctrl_bit.chen = 0;
    DMA1->clr = DMA1_FDT2_FLAG | DMA1_GL2_FLAG;
    DMA1_CHANNEL2->dtcnt = 6;
    DMA1_CHANNEL2->ctrl_bit.chen = 1;
    ADC1->ctrl2_bit.ocswtrg = 1;
}
static inline void adc_collect(void)
{
    if (!(DMA1->sts & DMA1_FDT2_FLAG)) return;
    uint8_t done = mux_addr;
    mux_addr = (uint8_t)((mux_addr + 1) & 7);
    GPIOB->odt = (GPIOB->odt & ~7u) | mux_addr;
    for (int c = 0; c < 4; c++) adc_val[c][done] = adc_dma[c];
    adc_val[4][0] = adc_dma[4];                                  /* wheels are not muxed */
    adc_val[5][0] = adc_dma[5];
    adc_armed = true;
}
static inline void adc_trigger(void) { if (adc_armed) { adc_armed = false; adc_start_block(); } }

static void adc_init(void)
{
    for (int p = 0; p < 6; p++) pin_mode(GPIOA, p, MODE_ANALOG, PULL_NONE);
    GPIOB->clr = 7u;
    for (int p = 0; p < 3; p++) pin_mode(GPIOB, p, MODE_OUT, PULL_NONE);
    CRM->apb2en |= 1u << 8;                                      /* ADC1 */
    __DSB();
    ADCCOM->cctrl_bit.adcdiv = 6;                                /* AHB / 8 = 27 MHz, as stock */
    ADC1->ctrl1_bit.sqen = 1;                                    /* scan the sequence */
    ADC1->ctrl2_bit.rpen = 0;
    ADC1->ctrl2_bit.dtalign = 0;
    ADC1->osq1_bit.oclen = 6 - 1;
    ADC1->spt2_bit.cspt0 = 7; ADC1->spt2_bit.cspt1 = 7; ADC1->spt2_bit.cspt2 = 7;   /* 239.5 cycles, as stock */
    ADC1->spt2_bit.cspt3 = 7; ADC1->spt2_bit.cspt4 = 7; ADC1->spt2_bit.cspt5 = 7;
    ADC1->osq3_bit.osn1 = 0; ADC1->osq3_bit.osn2 = 1; ADC1->osq3_bit.osn3 = 2;
    ADC1->osq3_bit.osn4 = 3; ADC1->osq3_bit.osn5 = 4; ADC1->osq3_bit.osn6 = 5;
    ADC1->ctrl2_bit.octesel = 7;                                 /* software trigger */
    ADC1->ctrl2_bit.octen = 1;
    ADC1->ctrl2_bit.ocdmaen = 1;
    ADC1->ctrl2_bit.adcen = 1;
    delay_ms(1);
    ADC1->ctrl2_bit.adcalinit = 1;
    for (uint32_t t = 0; ADC1->ctrl2_bit.adcalinit && t < 1000000u; t++) { }
    ADC1->ctrl2_bit.adcal = 1;
    for (uint32_t t = 0; ADC1->ctrl2_bit.adcal && t < 1000000u; t++) { }
    DMA1_CHANNEL2->ctrl = 0;
    DMA1_CHANNEL2->ctrl_bit.pwidth = 1;                          /* 16 bit */
    DMA1_CHANNEL2->ctrl_bit.mwidth = 1;
    DMA1_CHANNEL2->ctrl_bit.mincm = 1;
    DMA1_CHANNEL2->ctrl_bit.chpl = 1;
    DMA1_CHANNEL2->paddr = (uint32_t)&ADC1->odt;
    DMA1_CHANNEL2->maddr = (uint32_t)adc_dma;
    DMA1MUX_CHANNEL2->muxctrl_bit.reqsel = 0x05;                 /* ADC1 */
    adc_start_block();
}

/* ------------------------------------------------------------------ LEDs: 5-byte shift chain on SPI1 (PB3 clock, PB5
 * data, PB4 latch, PB8 chain enable) + SHIFT (PB9) and LOOP (PB7) on GPIO. Software PWM: LED_MAX frames, one frame
 * every 200 us. Chain bit n = byte n >> 3, bit n & 7, 0 = on; GPIO LEDs: high = on. */
const uint8_t PAD_LEDS[8][3] = {
    { 0x10, 0x11, 0x12 }, { 0x09, 0x0A, 0x0B }, { 0x13, 0x14, 0x15 }, { 0x16, 0x17, 0x08 },
    { 0x0C, 0x0D, 0x0E }, { 0x0F, 0x00, 0x01 }, { 0x02, 0x03, 0x04 }, { 0x05, 0x06, 0x07 } };
const uint8_t BTN_LEDS[24][2] = {
    { 0x18, NO_LED }, { 0x1F, NO_LED }, { 0x1E, NO_LED }, { 0x1D, NO_LED }, { 0x1C, NO_LED }, { 0x1B, NO_LED },
    { NO_LED, NO_LED }, { NO_LED, NO_LED },
    { 0x1A, 0x19 }, { 0x25, NO_LED }, { 0x20, NO_LED }, { LED_SHIFT, NO_LED }, { 0x27, 0x26 }, { 0x24, NO_LED },
    { NO_LED, NO_LED }, { NO_LED, NO_LED },
    { LED_LOOP, NO_LED }, { 0x23, NO_LED }, { 0x22, NO_LED }, { 0x21, NO_LED },
    { NO_LED, NO_LED }, { NO_LED, NO_LED }, { NO_LED, NO_LED }, { NO_LED, NO_LED } };

static volatile uint8_t led_level[LED_COUNT];
static uint8_t led_tx[LED_CHAIN_BITS / 8];
static uint8_t led_frame, led_phase;

void led_set(int n, uint8_t level) { if (n >= 0 && n < LED_COUNT) led_level[n] = level > LED_MAX ? LED_MAX : level; }
void pad_rgb(int p, uint8_t r, uint8_t g, uint8_t b)
{
    if (p < 0 || p > 7) return;
    led_set(PAD_LEDS[p][0], r); led_set(PAD_LEDS[p][1], g); led_set(PAD_LEDS[p][2], b);
}

static inline void led_start_frame(void)
{
    for (int i = 0; i < LED_CHAIN_BITS / 8; i++) {
        uint8_t b = 0xFF;
        for (int k = 0; k < 8; k++) if (led_frame < led_level[8 * i + k]) b &= (uint8_t)~(1u << k);
        led_tx[i] = b;
    }
    LO(GPIOB, 4);                                                /* latch low while shifting */
    DMA1_CHANNEL3->ctrl_bit.chen = 0;
    DMA1->clr = DMA1_FDT3_FLAG | DMA1_GL3_FLAG;
    DMA1_CHANNEL3->dtcnt = sizeof led_tx;
    DMA1_CHANNEL3->ctrl_bit.chen = 1;
    pin_set(GPIOB, 9, led_frame < led_level[LED_SHIFT]);
    pin_set(GPIOB, 7, led_frame < led_level[LED_LOOP]);
}
static inline void led_step(void)
{
    if (led_phase == 0) { led_start_frame(); led_phase = 1; return; }
    if (!(DMA1->sts & DMA1_FDT3_FLAG) || SPI1->sts_bit.bf) return;
    HI(GPIOB, 4);                                                /* latch the frame */
    led_frame = (uint8_t)((led_frame + 1) % LED_MAX);
    led_phase = 0;
}
static void led_init(void)
{
    HI(GPIOB, 4); pin_mode(GPIOB, 4, MODE_OUT, PULL_UP);
    LO(GPIOB, 8); pin_mode(GPIOB, 8, MODE_OUT, PULL_DOWN);       /* chain off until it holds all-off */
    LO(GPIOB, 9); pin_mode(GPIOB, 9, MODE_OUT, PULL_UP);
    LO(GPIOB, 7); pin_mode(GPIOB, 7, MODE_OUT, PULL_UP);
    pin_af(GPIOB, 3, 5, PULL_UP);
    pin_af(GPIOB, 5, 5, PULL_UP);
    CRM->apb2en |= 1u << 12;                                     /* SPI1 */
    __DSB();
    SPI1->ctrl1 = 0;
    SPI1->ctrl2 = 0;
    SPI1->ctrl1_bit.msten = 1;
    SPI1->ctrl1_bit.mdiv_l = 5;                                  /* / 64 = 3.4 MHz, as stock */
    SPI1->ctrl1_bit.swcsen = 1;
    SPI1->ctrl1_bit.swcsil = 1;
    SPI1->ctrl1_bit.slben = 1;                                   /* one-line, transmit only */
    SPI1->ctrl1_bit.slbtd = 1;
    SPI1->ctrl2_bit.dmaten = 1;
    SPI1->ctrl1_bit.spien = 1;
    DMA1_CHANNEL3->ctrl = 0;
    DMA1_CHANNEL3->ctrl_bit.dtd = 1;                             /* memory -> SPI */
    DMA1_CHANNEL3->ctrl_bit.mincm = 1;
    DMA1_CHANNEL3->paddr = (uint32_t)&SPI1->dt;
    DMA1_CHANNEL3->maddr = (uint32_t)led_tx;
    DMA1MUX_CHANNEL3->muxctrl_bit.reqsel = 0x0B;                 /* SPI1 TX */
    led_start_frame();                                           /* all levels 0: shift out all-off, latch, enable */
    for (uint32_t t = 0; (!(DMA1->sts & DMA1_FDT3_FLAG) || SPI1->sts_bit.bf) && t < 1000000u; t++) { }
    HI(GPIOB, 4);
    HI(GPIOB, 8);
}

/* ------------------------------------------------------------------ push encoder PF4/PF5 (stock algorithm) */
static uint8_t enc_prev, enc_moves;
static volatile int32_t enc_cnt;
int32_t enc_count(void) { return enc_cnt; }
static inline void enc_step(void)
{
    uint8_t s = (uint8_t)((GPIOF->idt >> 4) & 3);
    if (s == enc_prev) return;
    enc_moves++;
    if (s == 3) {                                                /* a detent: direction from the state before it */
        if (enc_moves >= 3) enc_cnt += enc_prev == 1 ? -1 : enc_prev == 2 ? 1 : 0;
        enc_moves = 0;
    }
    enc_prev = s;
}

/* ------------------------------------------------------------------ DIN MIDI out: USART1 TX on PB6 */
#define DINQ 256
static uint8_t dinq[DINQ];
static volatile uint16_t din_head, din_tail;
bool din_write(const uint8_t *b, int n)
{
    uint16_t used = (uint16_t)((din_head - din_tail) & (DINQ - 1));
    if (n <= 0 || used + n >= DINQ - 1) return false;
    uint16_t h = din_head;
    for (int i = 0; i < n; i++) { dinq[h] = b[i]; h = (uint16_t)((h + 1) & (DINQ - 1)); }
    din_head = h;                                                /* publish the whole message at once */
    return true;
}
static inline void din_step(void)
{
    if (din_tail != din_head && USART1->sts_bit.tdbe) {
        USART1->dt = dinq[din_tail];
        din_tail = (uint16_t)((din_tail + 1) & (DINQ - 1));
    }
}
static void din_init(void)
{
    pin_af(GPIOB, 6, 7, PULL_NONE);
    CRM->apb2en |= 1u << 4;                                      /* USART1 */
    __DSB();
    USART1->baudr = 216000000u / 31250u;                         /* APB2 216 MHz */
    USART1->ctrl1_bit.ten = 1;
    USART1->ctrl1_bit.uen = 1;
}

/* ------------------------------------------------------------------ TE1 clock in / out */
static volatile uint32_t te1_end, te1_edges, te1_last_edge;
static bool te1_prev;
static volatile uint32_t te1_q[8];                   /* tick time stamps of clock-in edges, for the tempo */
static volatile uint8_t te1_qh, te1_qt;
bool te1_pop(uint32_t *ts)
{
    if (te1_qt == te1_qh) return false;
    *ts = te1_q[te1_qt]; te1_qt = (uint8_t)((te1_qt + 1) & 7);
    return true;
}
void te1_pulse(uint16_t ms) { te1_end = g_ticks + ms * 50u; HI(GPIOA, 13); }
uint32_t te1_in_edges(void) { return te1_edges; }
bool te1_in_level(void) { return (GPIOA->idt >> 14) & 1u; }
static inline void te1_step(void)
{
    if ((GPIOA->odt >> 13 & 1u) && (int32_t)(g_ticks - te1_end) >= 0) LO(GPIOA, 13);
    bool v = (GPIOA->idt >> 14) & 1u;
    if (v && !te1_prev && g_ticks - te1_last_edge >= 50) {    /* rising edge, at least 1 ms after the last one */
        te1_edges++; te1_last_edge = g_ticks;
        uint8_t nh = (uint8_t)((te1_qh + 1) & 7);
        if (nh != te1_qt) { te1_q[te1_qh] = g_ticks; te1_qh = nh; }
    }
    te1_prev = v;
}
static void te1_init(void)
{
    LO(GPIOA, 13);
    pin_mode(GPIOA, 13, MODE_OUT, PULL_NONE);                    /* ends SWD until the next reset */
    pin_mode(GPIOA, 14, MODE_IN, PULL_NONE);                     /* the clock-in network has its own pull-down */
    te1_prev = te1_in_level();
}

/* ------------------------------------------------------------------ the 50 kHz tick */
static uint32_t tick_cyc, tick_period;            /* cycle count where the current tick began; cycles per tick */
void TMR3_GLOBAL_IRQHandler(void)
{
    TMR3->ists = 0;
    if (tick_period) {                               /* count the ticks that passed (several after a flash stall) */
        uint32_t n = (DWT->CYCCNT - tick_cyc) / tick_period;
        tick_cyc += n * tick_period;
        g_ticks += n;
    } else g_ticks++;
    matrix_step();
    enc_step();
    te1_step();
    din_step();
    static uint8_t div;
    if (++div == 5) div = 0;
    if (div == 0) adc_collect();
    else if (div == 1) adc_trigger();
    else if (div == 2) led_step();
}

void board_init(void)
{
    CRM->ahben1 |= (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 22);   /* GPIO A-D, F, DMA1 */
    __DSB();
    DMA1->muxsel_bit.tblsel = 1;                                 /* DMA requests through DMAMUX */
    matrix_init();
    pin_mode(GPIOA, 7, MODE_IN, PULL_UP);                        /* sustain pedal */
    pin_mode(GPIOF, 4, MODE_IN, PULL_UP);                        /* encoder A / B */
    pin_mode(GPIOF, 5, MODE_IN, PULL_UP);
    enc_prev = (uint8_t)((GPIOF->idt >> 4) & 3);
    adc_init();
    led_init();
    din_init();
    te1_init();
    CRM->apb1en |= 1u << 1;                                      /* TMR3, clocked at 2 x APB1 = 216 MHz */
    __DSB();
    TMR3->div = 0;
    TMR3->pr = 216000000u / 50000u - 1;
    TMR3->iden_bit.ovfien = 1;
    NVIC_SetPriority(TMR3_GLOBAL_IRQn, 1);
    NVIC_EnableIRQ(TMR3_GLOBAL_IRQn);
    tick_period = g_cyc_ok ? TMR3->pr + 1u : 0;      /* TMR3 runs at the CPU clock (2 x APB1, or APB1 = CPU at 8 MHz) */
    tick_cyc = DWT->CYCCNT - tick_period / 2;        /* half a tick early: entry latency never loses a count */
    TMR3->ctrl1_bit.tmren = 1;
}

/* ------------------------------------------------------------------ LCD: SPI2 (PB13 SCK, PB15 MOSI, AF5),
 * CS PB12, D/C PB14 (0 = command), RESET PB11, backlight PB10. Init sequence copied from Akai's firmware. */
uint16_t lcd_fb[LCD_H][LCD_W];

static void spi_byte(uint8_t b)
{
    while (!SPI2->sts_bit.tdbe) { }
    SPI2->dt = b;
}
static void spi_wait(void)
{
    while (!SPI2->sts_bit.tdbe) { }
    while (SPI2->sts_bit.bf) { }
}
static void lcd_cmd(uint8_t c, const uint8_t *data, int n)
{
    LO(GPIOB, 12);                                               /* CS */
    LO(GPIOB, 14);                                               /* command */
    spi_byte(c);
    spi_wait();
    HI(GPIOB, 14);                                               /* data */
    for (int i = 0; i < n; i++) spi_byte(data[i]);
    spi_wait();
    HI(GPIOB, 12);
}

static const uint8_t LCD_INIT[] = {   /* command, data count, data... (0xFF ends) */
    0xB1, 3, 0x05, 0x3C, 0x3C,
    0xB2, 3, 0x05, 0x3C, 0x3C,
    0xB3, 6, 0x05, 0x3C, 0x3C, 0x05, 0x3C, 0x3C,
    0xB4, 1, 0x07,
    0xC0, 3, 0xE9, 0x09, 0x04,
    0xC1, 1, 0xC5,
    0xC2, 2, 0x0D, 0x00,
    0xC3, 2, 0x8D, 0x6A,
    0xC4, 2, 0x8D, 0xEE,
    0xC5, 1, 0x15,
    0x36, 1, 0x68,                                               /* landscape, BGR panel */
    0x3A, 1, 0x05,                                               /* RGB565 */
    0x2A, 4, 0x00, 0x18, 0x00, 0x67,
    0x2B, 4, 0x00, 0x00, 0x00, 0x9F,
    0xE0, 16, 0x07, 0x0E, 0x08, 0x07, 0x10, 0x07, 0x02, 0x07, 0x09, 0x0F, 0x25, 0x36, 0x00, 0x08, 0x04, 0x10,
    0xE1, 16, 0x0A, 0x0D, 0x08, 0x07, 0x0F, 0x07, 0x02, 0x07, 0x09, 0x0F, 0x25, 0x35, 0x00, 0x09, 0x04, 0x10,
    0xFC, 1, 0xC0,
    0x3A, 1, 0x05,
    0x13, 0,                                                     /* normal display on */
    0xFF
};

void lcd_init(void)
{
    CRM->apb1en |= (1u << 14);                                   /* SPI2 clock */
    __DSB();
    LO(GPIOB, 10);                                               /* backlight off while the panel starts */
    HI(GPIOB, 11);
    HI(GPIOB, 12);
    HI(GPIOB, 14);
    for (int p = 10; p <= 12; p++) pin_mode(GPIOB, p, MODE_OUT, PULL_NONE);
    pin_mode(GPIOB, 14, MODE_OUT, PULL_NONE);
    pin_af(GPIOB, 13, 5, PULL_NONE);
    pin_af(GPIOB, 15, 5, PULL_NONE);
    /* master, mode 0, 8 bit, MSB first, APB1 108 MHz / 8 = 13.5 MHz (stock), software CS, one-line transmit only */
    SPI2->ctrl1 = 0;
    SPI2->ctrl2 = 0;
    SPI2->ctrl1_bit.msten = 1;
    SPI2->ctrl1_bit.mdiv_l = 2;                                  /* / 8 */
    SPI2->ctrl1_bit.swcsen = 1;
    SPI2->ctrl1_bit.swcsil = 1;
    SPI2->ctrl1_bit.slben = 1;
    SPI2->ctrl1_bit.slbtd = 1;
    SPI2->ctrl1_bit.spien = 1;

    HI(GPIOB, 11); delay_ms(1);                                  /* hardware reset */
    LO(GPIOB, 11); delay_ms(2);
    HI(GPIOB, 11); delay_ms(10);
    lcd_cmd(0x11, 0, 0);                                         /* sleep out */
    delay_ms(120);
    for (const uint8_t *p = LCD_INIT; *p != 0xFF; p += 2 + p[1]) lcd_cmd(p[0], p + 2, p[1]);
    lcd_cmd(0x29, 0, 0);                                         /* display on */
    SPI2->ctrl2_bit.dmaten = 1;
    DMA1_CHANNEL1->ctrl = 0;
    DMA1_CHANNEL1->ctrl_bit.dtd = 1;                             /* memory -> SPI2 */
    DMA1_CHANNEL1->ctrl_bit.mincm = 1;
    DMA1_CHANNEL1->paddr = (uint32_t)&SPI2->dt;
    DMA1_CHANNEL1->maddr = (uint32_t)lcd_fb;
    DMA1MUX_CHANNEL1->muxctrl_bit.reqsel = 0x0D;                 /* SPI2 TX */
    lcd_flush();                                                 /* a defined first frame before the light */
    while (lcd_busy()) { }
    HI(GPIOB, 10);                                               /* backlight */
}

/* The frame goes out by DMA (DMA1 channel 1, SPI2 TX), about 15 ms at 13.5 MHz, while the main loop keeps running.
 * lcd_busy() also finishes the transfer (CS high) once the last byte has left. Don't draw while it is busy. */
static bool lcd_sending;
bool lcd_busy(void)
{
    if (!lcd_sending) return false;
    if (!(DMA1->sts & DMA1_FDT1_FLAG) || !SPI2->sts_bit.tdbe || SPI2->sts_bit.bf) return true;
    HI(GPIOB, 12);
    lcd_sending = false;
    return false;
}
void lcd_flush(void)
{
    static const uint8_t CASET[4] = { 0x00, 0x00, 0x00, 0x9F };  /* x 0..159 */
    static const uint8_t RASET[4] = { 0x00, 0x18, 0x00, 0x67 };  /* y 24..103: the 80-row panel's offset */
    if (lcd_busy()) return;
    lcd_cmd(0x2A, CASET, 4);
    lcd_cmd(0x2B, RASET, 4);
    lcd_cmd(0x2C, 0, 0);
    LO(GPIOB, 12);                                               /* CS low, D/C high: pixel data */
    HI(GPIOB, 14);
    DMA1_CHANNEL1->ctrl_bit.chen = 0;
    DMA1->clr = DMA1_FDT1_FLAG | DMA1_GL1_FLAG;
    DMA1_CHANNEL1->dtcnt = sizeof lcd_fb;
    DMA1_CHANNEL1->ctrl_bit.chen = 1;
    lcd_sending = true;
}
