#pragma once
#include <stdint.h>
/* one MIDI channel message (2 or 3 bytes) to USB (when the host has us configured) and to the DIN socket */
void midi_out(uint8_t status, uint8_t d1, uint8_t d2);
