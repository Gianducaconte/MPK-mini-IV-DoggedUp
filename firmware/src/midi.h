/* MPK mini IV DoggedUp: MIDI output to USB and DIN. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
void midi3(uint8_t status, uint8_t d1, uint8_t d2);   /* channel message; program change / pressure ignore d2 */
void midi1(uint8_t rt);                               /* realtime byte (clock, start, stop) */
void midi_flush(void);                                /* main loop: hand queued packets to USB */
void midi_panic(uint16_t ch_mask);                    /* sustain off + all notes off on these channels */
void midi_sysex(const uint8_t *m, int n);              /* a whole F0 ... F7 message to USB (backup replies); one at a time */
extern bool g_din_out;                                /* also send to the 5-pin socket */
