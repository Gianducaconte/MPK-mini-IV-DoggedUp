/* MPK mini IV DoggedUp: Artery header configuration. Only the register definitions of the peripherals we touch;
 * no Artery driver code is linked (the firmware writes the registers itself, like the mk3 firmware). */
#pragma once
#define HEXT_VALUE           ((uint32_t)12000000)   /* the IV's crystal (hardware map: PF0/PF1, 12 MHz) */
#define HEXT_STARTUP_TIMEOUT ((uint16_t)0x3000)
#define HICK_VALUE           ((uint32_t)8000000)
#include "at32f402_405_adc.h"
#include "at32f402_405_crm.h"
#include "at32f402_405_debug.h"
#include "at32f402_405_dma.h"
#include "at32f402_405_flash.h"
#include "at32f402_405_gpio.h"
#include "at32f402_405_misc.h"
#include "at32f402_405_pwc.h"
#include "at32f402_405_spi.h"
#include "at32f402_405_tmr.h"
#include "at32f402_405_usart.h"
#include "at32f402_405_wdt.h"
