#pragma once
/* CFG_TUSB_MCU comes from the Makefile (OPT_MCU_AT32F402_405): rhport 0 = OTGFS1 */
#define CFG_TUSB_OS             OPT_OS_NONE
#define CFG_TUD_ENABLED         1
/* OTGFS1 is a full-speed port. The part define (AT32F405...) makes TinyUSB assume a high-speed port
 * (TUP_RHPORT_HIGHSPEED) unless this is set: build 0.01 enumerated but was never configured by macOS. */
#define CFG_TUD_MAX_SPEED       OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE  64
#define CFG_TUD_MIDI            1
#define CFG_TUD_MIDI_RX_BUFSIZE 128
#define CFG_TUD_MIDI_TX_BUFSIZE 256
#define CFG_TUD_CDC 0
#define CFG_TUD_MSC 0
#define CFG_TUD_HID 0
#define CFG_TUD_VENDOR 0
