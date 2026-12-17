/* MPK mini IV DoggedUp: projects 1-99, each with 16 patterns, kept in the record store (store.h). Hardware independent,
 * so the host test runs it on a simulated flash.
 *   global record   the device-wide settings and the project in use
 *   project record  the project's settings (tempo, track channels, generator, arp, effects), its current pattern and
 *                   which tracks evolve
 *   pattern         the loop's events (5 bytes each, hidden ones left out) in chunk records, then a header record
 *                   with the pattern's sound and bars. An empty pattern is a deleted header.
 * A pattern save copies the loop at once and writes it a few words at a time (proj_poll), so playing goes on. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "store.h"
#include "looper.h"

#define PROJECTS 99
#define PATTERNS 16

typedef struct { uint8_t root, sound, voicing, scale_chords, loop_len; } pat_meta_t;   /* a pattern's sound and bars */

void proj_init(const store_flash_t *f);

/* patterns (pat 0-15) */
int  proj_pattern_save(uint8_t proj, uint8_t pat, const looper_t *l, const pat_meta_t *m);
                                                     /* 1 = started (or done), 0 = no room (clean up first), -1 = error */
uint32_t proj_pattern_need(const looper_t *l);      /* free bytes a save of this loop needs */
int  proj_poll(int max_words);                      /* the running save: 1 = just finished, 0 = working / idle, -1 = failed */
bool proj_busy(void);
bool proj_finish(void);                             /* complete the running save now (blocks); false = it failed */
int  proj_pattern_load(uint8_t proj, uint8_t pat, looper_t *l, pat_meta_t *m);
                                                     /* 1 = loaded, 0 = empty (loop cleared), -1 = damaged (loop cleared) */
bool proj_pattern_exists(uint8_t proj, uint8_t pat);
uint16_t proj_pattern_mask(uint8_t proj);           /* bit p = pattern p has notes */
bool proj_copy_patterns(uint8_t from, uint8_t to);  /* all 16, flash to flash; a pattern empty in `from` is emptied in `to` */

/* settings records (S in settings.h) */
bool proj_save_project(uint8_t proj, uint8_t pattern, uint16_t evolve);
int  proj_load_project(uint8_t proj, uint8_t *pattern, uint16_t *evolve);   /* 1 = loaded, 0 = new: project defaults */
bool proj_save_global(uint8_t project);
bool proj_load_global(uint8_t *project);            /* the device-wide settings and the last project, if saved */
uint32_t proj_project_crc(uint8_t pattern, uint16_t evolve);   /* changes when the project record would change */
uint32_t proj_global_crc(uint8_t project);

/* memory */
bool proj_make_room(uint32_t need);                 /* clean up until `need` bytes are free (erases: stalls) */
