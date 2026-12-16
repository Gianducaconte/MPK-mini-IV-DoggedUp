#pragma once
#include <stdbool.h>
void usb_init(void);
void usb_poll(void);    /* main loop: USB work and incoming MIDI */
bool usb_mounted(void); /* the host configured us (MIDI port exists) */
