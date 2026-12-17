/* MPK mini IV DoggedUp: main loop. Play layer + looper + clock jacks + patterns in flash + set backup (app.c), the
 * colour screen (ui.c). The version comes from the Makefile (VERSION). */
#include "at32f402_405.h"
#include "board.h"
#include "inputs.h"
#include "app.h"
#include "midi.h"
#include "usb.h"

int main(void)
{
    bool xtal = clock_init();
    __enable_irq();
    board_init();
    char build[16] = "build ";                                       /* "00.14" -> "build 0.14" */
    for (int i = 0, k = 6; FW_VERSION[i + 1] && k < 15; i++) build[k++] = FW_VERSION[i + 1], build[k] = 0;
    ui_splash(xtal ? build : "no crystal: 8 MHz", !xtal);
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
