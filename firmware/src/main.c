/* MPK mini IV DoggedUp: main loop. Play layer + looper + clock jacks + projects in flash + project backup (app.c), the
 * colour screen (ui.c). The version comes from the Makefile (VERSION). */
#include "at32f402_405.h"
#include "board.h"
#include "gfx.h"
#include "inputs.h"
#include "app.h"
#include "midi.h"
#include "usb.h"

int main(void)
{
    bool xtal = clock_init();
    __enable_irq();
    board_init();
    gfx_clear(RGB(0, 0, 0));
    gfx_text_center(10, "DoggedUp", 3, RGB(255, 150, 0));
    gfx_text_center(40, "MPK mini IV", 2, RGB(255, 255, 255));
    char build[16] = "build ";                                       /* "00.14" -> "build 0.14" */
    for (int i = 0, k = 6; FW_VERSION[i + 1] && k < 15; i++) build[k++] = FW_VERSION[i + 1], build[k] = 0;
    gfx_text_center(64, xtal ? build : "NO CRYSTAL: 8 MHz", 1, xtal ? RGB(140, 140, 140) : RGB(255, 60, 60));
    lcd_init();
    inputs_init();
    app_init();
    if (xtal) usb_init();                /* USB needs the PLL's 48 MHz */
    uint32_t last = 0;
    for (;;) {
        if (xtal) usb_poll();
        inputs_poll();
        input_ev_t e;
        while (inputs_pop(&e)) app_event(&e);
        app_poll();
        midi_flush();
        if (g_ms - last >= 40 && !lcd_busy()) { last = g_ms; ui_draw(); lcd_flush(); }
    }
}
