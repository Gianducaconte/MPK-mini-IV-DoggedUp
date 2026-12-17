/* MPK mini IV DoggedUp: 12 MHz crystal -> PLL -> 216 MHz system clock, 48 MHz USB clock; 1 kHz SysTick.
 * Same settings as Akai's firmware and Artery's reference setup: PLL 12 MHz / 1 x 72 = 864 MHz, / 4 = 216 MHz,
 * PLLU / 18 = 48 MHz; AHB / 1, APB2 / 1 (216 MHz), APB1 / 2 (108 MHz); flash 6 wait states; LDO 1.3 V. */
#include "at32f402_405.h"
#include "board.h"

volatile uint32_t g_ms;
unsigned int SystemCoreClock = 8000000;     /* Artery's header names it system_core_clock */

/* Time from the CPU's cycle counter: an interrupt that comes late (the CPU stalls while the flash is written or erased)
 * still counts every millisecond and every tick that passed, so the tempo doesn't slow down during a save. */
bool g_cyc_ok;                              /* the cycle counter runs (else: one count per interrupt) */
static uint32_t ms_cyc, ms_period;
void SysTick_Handler(void)
{
    if (!ms_period) { g_ms++; return; }
    uint32_t n = (DWT->CYCCNT - ms_cyc) / ms_period;
    ms_cyc += n * ms_period;
    g_ms += n;
}
static bool systick_start(uint32_t period)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    uint32_t a = DWT->CYCCNT;
    for (volatile int i = 0; i < 4; i++) { }
    g_cyc_ok = DWT->CYCCNT != a;
    SysTick_Config(period);
    ms_cyc = DWT->CYCCNT - period / 2;              /* half a period early: entry latency never loses a count */
    ms_period = g_cyc_ok ? period : 0;
    return true;
}

void delay_ms(uint32_t ms) { for (uint32_t t = g_ms; g_ms - t < ms; ) { } }

bool clock_init(void)
{
    /* 1. Run from the internal 8 MHz clock while the PLL is changed (the bootloader may have left it on). */
    CRM->ctrl_bit.hicken = 1;
    while (!CRM->ctrl_bit.hickstbl) { }
    CRM->cfg_bit.sclksel = 0;                       /* HICK */
    while (CRM->cfg_bit.sclksts != 0) { }
    CRM->ctrl_bit.pllen = 0;
    while (CRM->ctrl_bit.pllstbl) { }

    /* 2. Flash wait states and core voltage for 216 MHz, set while still slow. */
    FLASH->psr = 0x156;                             /* 6 wait states + prefetch, exactly as the stock firmware */
    CRM->apb1en_bit.pwcen = 1;
    PWC->ldoov = (PWC->ldoov & 0x10u) | 3u;         /* LDO 1.3 V */

    /* 3. Crystal. If it doesn't start, stay on HICK: slow, but the unit still boots and USB update mode stays
     *    reachable through the bootloader (SHIFT + UNDO). */
    CRM->ctrl_bit.hexten = 1;
    uint32_t t = 0;
    while (!CRM->ctrl_bit.hextstbl) { if (++t > 2000000u) { SystemCoreClock = 8000000; systick_start(8000); return false; } }

    /* 4. PLL from the crystal, then switch with Artery's auto-step so the current doesn't jump at once. */
    CRM->pllcfg_bit.pllrcs = 1;                     /* HEXT */
    CRM->pllcfg_bit.pllms = 1;
    CRM->pllcfg_bit.pllns = 72;
    CRM->pllcfg_bit.pllfp = 2;                      /* / 4 */
    CRM->pllcfg_bit.pllfu = 5;                      /* / 18 -> USB 48 MHz */
    CRM->pllcfg_bit.plluen = 1;
    CRM->ctrl_bit.pllen = 1;
    while (!CRM->ctrl_bit.pllstbl) { }
    for (t = 0; !CRM->ctrl_bit.pllustbl && t < 2000000u; t++) { }   /* USB clock: don't hang the test on it */
    CRM->misc2_bit.pllu_usb48_sel = 0;              /* USB clock from PLLU */
    CRM->cfg_bit.ahbdiv = 0;
    CRM->cfg_bit.apb2div = 0;
    CRM->cfg_bit.apb1div = 4;                       /* / 2 */
    CRM->misc2_bit.auto_step_en = 3;
    CRM->cfg_bit.sclksel = 2;                       /* PLL */
    while (CRM->cfg_bit.sclksts != 2) { }
    CRM->misc2_bit.auto_step_en = 0;

    SystemCoreClock = 216000000;
    systick_start(216000);                          /* 1 kHz */
    return true;
}
