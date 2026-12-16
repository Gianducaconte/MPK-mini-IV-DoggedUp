/* MPK mini IV DoggedUp: 12 MHz crystal -> PLL -> 216 MHz system clock, 48 MHz USB clock; 1 kHz SysTick.
 * Same settings as Akai's firmware and Artery's reference setup: PLL 12 MHz / 1 x 72 = 864 MHz, / 4 = 216 MHz,
 * PLLU / 18 = 48 MHz; AHB / 1, APB2 / 1 (216 MHz), APB1 / 2 (108 MHz); flash 6 wait states; LDO 1.3 V. */
#include "at32f402_405.h"
#include "board.h"

volatile uint32_t g_ms;
unsigned int SystemCoreClock = 8000000;     /* Artery's header names it system_core_clock */

void SysTick_Handler(void) { g_ms++; }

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
    while (!CRM->ctrl_bit.hextstbl) { if (++t > 2000000u) { SystemCoreClock = 8000000; SysTick_Config(8000); return false; } }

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
    SysTick_Config(216000);                         /* 1 kHz */
    return true;
}
