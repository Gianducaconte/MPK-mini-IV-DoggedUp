/* MPK mini IV DoggedUp: build 0.03, the controls test (testpage.c says what it does). */
#include "at32f402_405.h"
#include "board.h"
#include "gfx.h"
#include "inputs.h"
#include "testpage.h"
#include "usb.h"

int main(void)
{
    bool xtal = clock_init();
    __enable_irq();
    board_init();
    gfx_clear(RGB(0, 0, 0));
    gfx_text_center(10, "DoggedUp", 3, RGB(255, 150, 0));
    gfx_text_center(40, "CONTROLS TEST", 2, RGB(255, 255, 255));
    gfx_text_center(64, xtal ? "build 0.04" : "NO CRYSTAL: 8 MHz", 1, xtal ? RGB(140, 140, 140) : RGB(255, 60, 60));
    lcd_init();
    inputs_init();
    testpage_init();
    if (xtal) usb_init();                /* USB needs the PLL's 48 MHz */
    uint32_t last = 0;
    for (;;) {
        if (xtal) usb_poll();
        inputs_poll();
        input_ev_t e;
        while (inputs_pop(&e)) testpage_event(&e);
        if (g_ms - last >= 60) { last = g_ms; if (testpage_draw()) lcd_flush(); }
    }
}
