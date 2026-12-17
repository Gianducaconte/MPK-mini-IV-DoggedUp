/* MPK mini IV DoggedUp: backup of the set (16 patterns + setup + device settings) over USB MIDI (tools/mpk_patterns.py).
 * The computer asks, the keyboard answers, one message at a time, so nothing can run ahead of a flash write.
 *   message: F0 7D 44 55 <cmd> <seq> <data, 7-bit packed> F7   (7D = non-commercial id, "DU" = DoggedUp)
 *   requests: 01 info, 02 device settings, 03 setup, 04 pattern i copy c head, 05 its bytes at off
 *             10 restore begin, 11 put device settings, 12 put setup, 13 put pattern i copy c head, 14 put its bytes
 *             at off, 15 pattern i copy c done (checked and written), 16 restore end, 17 empty pattern i copy c
 *   copy: 0 = the saved one, 1 = the working one (unsaved changes) 
 *   replies:  the request | 0x40 with its data, or 7F <status> (backup_status_t). seq is echoed.
 * Records travel as stored (numbered settings fields, settings.h), patterns as their events (5 bytes each, project.c),
 * so a backup taken on one firmware restores on a later one. Protocol 2 (1 was the projects of 0.14 before release).
 * Hardware independent (host test: test/sim_device.c). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define BACKUP_MAX_SYSEX 420                         /* longest message either way, F0 and F7 included */
#define BACKUP_DATA_MAX  192                         /* pattern bytes per message */
typedef enum { BK_OK = 0, BK_BAD_MESSAGE = 1, BK_NO_ROOM = 2, BK_BAD_DATA = 3, BK_NOT_RESTORING = 4, BK_FLASH = 5 } backup_status_t;

void backup_init(void (*send)(const uint8_t *m, int n));
void backup_sysex(const uint8_t *m, int n, uint32_t now_ms);   /* a whole F0 ... F7 message; others are ignored */
void backup_poll(uint32_t now_ms);                  /* a restore left hanging for 30 s ends (the keyboard reloads) */
bool backup_restoring(void);                        /* autosave holds off while true */

/* the app's side (app.c; test/sim_device.c) */
void app_backup_flush(void);                        /* a backup starts: what is only in RAM goes to flash */
void app_backup_begin(void);                        /* a restore starts: stop, save, show it */
void app_backup_end(bool ok);                       /* a restore ended: load the setup and the pattern again */
uint8_t app_current_pattern(void);
const char *app_version(void);                      /* "00.14" */
