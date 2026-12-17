/* MPK mini IV DoggedUp: MIDI output (from OPENMPK3's app.c). Every channel message goes through a queue and is handed
 * to TinyUSB as a whole packet when there is room, so a burst never drops a note-off (a dropped note-off = a note stuck
 * on the synth). When the queue is nearly full, note-ons and CCs are dropped first; note-offs always get in.
 * The DIN socket gets the same messages through the tick-driven UART queue (board.c). */
#include "midi.h"
#include "board.h"
#include "tusb.h"

bool g_din_out = true;

#define OUTQ 128
static uint8_t outq[OUTQ][4];
static uint16_t outq_head, outq_tail;
static uint16_t outq_count(void) { return (uint16_t)((outq_head + OUTQ - outq_tail) % OUTQ); }

/* one SysEx reply (backup.c), as USB-MIDI packets, sent after the queued notes; USB only */
#define SXQ ((420 + 2) / 3)
static uint8_t sxq[SXQ][4];
static uint16_t sxq_n, sxq_pos;

void midi_flush(void)
{
    while (outq_tail != outq_head && tud_midi_mounted()) {
        if (!tud_midi_packet_write(outq[outq_tail])) break;
        outq_tail = (uint16_t)((outq_tail + 1) % OUTQ);
    }
    while (outq_tail == outq_head && sxq_pos < sxq_n && tud_midi_mounted()) {
        if (!tud_midi_packet_write(sxq[sxq_pos])) break;
        sxq_pos++;
    }
    if (!tud_midi_mounted()) { outq_tail = outq_head; sxq_pos = sxq_n; }   /* nobody listening on USB: drop it */
}

void midi_sysex(const uint8_t *m, int n)
{
    sxq_n = sxq_pos = 0;                             /* a newer reply replaces one not yet sent */
    for (int i = 0; i < n && sxq_n < SXQ; i += 3) {
        int left = n - i;
        uint8_t *p = sxq[sxq_n++];
        p[1] = m[i]; p[2] = left > 1 ? m[i + 1] : 0; p[3] = left > 2 ? m[i + 2] : 0;
        p[0] = left > 3 ? 0x04 : left == 3 ? 0x07 : left == 2 ? 0x06 : 0x05;   /* CIN: continues / ends with 3, 2, 1 bytes */
    }
    midi_flush();
}

void midi3(uint8_t s, uint8_t a, uint8_t b)
{
    uint8_t hi = s & 0xF0;
    int n = (hi == 0xC0 || hi == 0xD0) ? 2 : 3;
    uint8_t m[3] = { s, (uint8_t)(a & 0x7F), (uint8_t)(b & 0x7F) };
    if (g_din_out) din_write(m, n);
    bool is_off = hi == 0x80 || (hi == 0x90 && b == 0);
    if (outq_count() >= OUTQ - 1) { midi_flush(); if (outq_count() >= OUTQ - 1) return; }
    if (!is_off && outq_count() >= OUTQ - 16) return;               /* keep the last 16 slots for note-offs */
    uint8_t *p = outq[outq_head];
    p[0] = (uint8_t)(hi >> 4); p[1] = s; p[2] = m[1]; p[3] = n == 3 ? m[2] : 0;   /* cable 0, CIN = status nibble */
    outq_head = (uint16_t)((outq_head + 1) % OUTQ);
    midi_flush();
}

void midi1(uint8_t rt)
{
    if (g_din_out) din_write(&rt, 1);
    if (outq_count() >= OUTQ - 16) return;
    uint8_t *p = outq[outq_head]; p[0] = 0x0F; p[1] = rt; p[2] = p[3] = 0;
    outq_head = (uint16_t)((outq_head + 1) % OUTQ);
    midi_flush();
}

void midi_panic(uint16_t ch_mask)
{
    for (int ch = 0; ch < 16; ch++)
        if (ch_mask >> ch & 1) { midi3((uint8_t)(0xB0 | ch), 64, 0); midi3((uint8_t)(0xB0 | ch), 123, 0); }
}
