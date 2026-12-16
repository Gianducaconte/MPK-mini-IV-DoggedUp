/* MPK mini IV DoggedUp: MIDI output to USB and DIN. */
#include "midi.h"
#include "board.h"
#include "tusb.h"

void midi_out(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint8_t hi = status & 0xF0;
    int n = (hi == 0xC0 || hi == 0xD0) ? 2 : 3;
    uint8_t m[3] = { status, d1 & 0x7F, d2 & 0x7F };
    if (tud_mounted()) {
        uint8_t pkt[4] = { (uint8_t)(hi >> 4), m[0], m[1], n == 3 ? m[2] : 0 };   /* cable 0, CIN = status nibble */
        tud_midi_packet_write(pkt);
    }
    din_write(m, n);
}
