/* MPK mini IV DoggedUp: TinyUSB glue (OTGFS1 = rhport 0) and incoming SysEx: Akai's update-mode command, and the
 * project backup (backup.c). */
#include "at32f402_405.h"
#include "tusb.h"
#include "board.h"
#include "usb.h"
#include "app.h"
#include "backup.h"

void OTGFS1_IRQHandler(void) { tud_int_handler(0); }
uint32_t tusb_time_millis_api(void) { return g_ms; }

#define OTGFS1_GCCFG (*(volatile uint32_t *)(OTGFS1_BASE + 0x38))
#define GCCFG_VBUSIG (1u << 21)          /* the IV has no VBUS sense pin (PA9 unused): ignore VBUS */

void usb_init(void)
{
    CRM->ahben2 |= (1u << 7);            /* OTGFS1 clock (48 MHz from PLLU, clock.c) */
    __DSB();
    /* startup.c reset the core, so D+ is off. Stay detached long enough for the host to notice the bootloader (or
     * the stock firmware) is gone before this device appears. */
    while (g_ms < 300) { }
    OTGFS1_GCCFG |= GCCFG_VBUSIG;
    NVIC_SetPriority(OTGFS1_IRQn, 2);
    tusb_rhport_init_t d = { .role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL };
    tusb_init(0, &d);
}

/* Akai's "enter update mode": F0 47 <dev> 5D 74 00 00 F7. A software reset without the power-on flag (startup.c
 * clears it) makes the bootloader stay in update mode, so tools/mpk_flash.py update-mode works with this build too. */
static void sysex_done(const uint8_t *m, int n)
{
    if (n == 8 && m[0] == 0xF0 && m[1] == 0x47 && m[3] == 0x5D && m[4] == 0x74 && m[5] == 0 && m[6] == 0 && m[7] == 0xF7) {
        tud_disconnect();
        delay_ms(20);
        NVIC_SystemReset();
    }
    if (n > 4 && m[1] == 0x7D) backup_sysex(m, n, g_ms);
}

bool usb_mounted(void) { return tud_mounted(); }

void usb_poll(void)
{
    static uint8_t sx[BACKUP_MAX_SYSEX];
    static int n = -1;                   /* -1: not inside a SysEx */
    uint8_t p[4];
    tud_task();
    while (tud_midi_available() && tud_midi_packet_read(p)) {
        uint8_t cin = p[0] & 0x0F;
        if (cin < 0x4 || cin > 0x7) { if (!(cin == 0x5 && p[1] == 0xF7)) app_midi_in(p); continue; }
        int len = cin == 0x4 || cin == 0x7 ? 3 : cin == 0x6 ? 2 : cin == 0x5 ? 1 : 0;
        for (int i = 1; i <= len; i++) {
            uint8_t b = p[i];
            if (b == 0xF0) n = 0;
            if (n < 0) continue;
            if (n < (int)sizeof sx) sx[n] = b;
            n++;
            if (b == 0xF7) { if (n <= (int)sizeof sx) sysex_done(sx, n); n = -1; }
        }
    }
}
