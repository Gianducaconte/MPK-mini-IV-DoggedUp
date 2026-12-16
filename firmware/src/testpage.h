#pragma once
#include "inputs.h"
void testpage_init(void);
void testpage_event(const input_ev_t *e);   /* plays MIDI, lights LEDs, logs the control */
bool testpage_draw(void);                   /* true if the frame changed */
