/* MPK mini IV DoggedUp: the set of 16 patterns, each with 16 tracks, kept in the record store (store.h). Hardware
 * independent, so the host tests run it on a simulated flash.
 *   global record  the device-wide settings (the menu)                                     store key 0 / 0
 *   setup record   what the 16 patterns share: track channels, generator, arp; and the     store key 1 / 0
 *                  pattern in use
 *   pattern p      two copies: the SAVED one (written only by SAVE)                        store key 1 / 1 + p
 *                  and a WORKING one, there only while the pattern has unsaved changes     store key 1 / 17 + p
 *                  Each: the loop's events (5 bytes each, hidden ones left out) in chunk records, then a header
 *                  record with the pattern's own settings (key, scale or style, bars, tempo, MIDI effects, as
 *                  numbered fields) and which tracks evolve. An empty copy is a deleted header.
 * A pattern save copies the loop at once and writes it a few words at a time (proj_poll), so playing goes on.
 * Every firmware update erases all of it: tools/mpk_patterns.py keeps sets on the computer. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "store.h"
#include "looper.h"

#define PATTERNS 16
#define SET      1                                   /* the store's key for the set */
enum { PAT_SAVED = 0, PAT_WORK = 1 };                /* a pattern's two copies */
#define PAT_SETTINGS_MAX 96

typedef struct { uint16_t evolve; uint8_t len; uint8_t s[PAT_SETTINGS_MAX]; } pat_meta_t;   /* a pattern's own settings */
void proj_meta_take(pat_meta_t *m, uint16_t evolve);   /* from S (settings.h, SK_PATTERN fields) */
void proj_meta_apply(const pat_meta_t *m);             /* into S: the pattern's fields to their defaults, then m's */
uint32_t proj_meta_crc(const pat_meta_t *m);

void proj_init(const store_flash_t *f);

/* patterns (pat 0-15, copy PAT_SAVED / PAT_WORK) */
int  proj_pattern_save(uint8_t pat, uint8_t copy, const looper_t *l, const pat_meta_t *m);
                                                     /* 1 = started (or done), 0 = no room (clean up first), -1 = error */
uint32_t proj_pattern_need(const looper_t *l);      /* free bytes a save of this loop needs */
int  proj_poll(int max_words);                      /* the running save: 1 = just finished, 0 = working / idle, -1 = failed */
bool proj_busy(void);
bool proj_finish(void);                             /* complete the running save now (blocks); false = it failed */
int  proj_pattern_load(uint8_t pat, uint8_t copy, looper_t *l, pat_meta_t *m);
                                                     /* 1 = loaded, 0 = empty (loop cleared), -1 = damaged (loop cleared) */
bool proj_pattern_has(uint8_t pat, uint8_t copy);
bool proj_pattern_drop(uint8_t pat, uint8_t copy);  /* delete that copy */
uint16_t proj_pattern_mask(void);                   /* bit p = pattern p has notes (either copy) */
uint16_t proj_unsaved_mask(void);                   /* bit p = pattern p has a working copy */

/* settings records (S in settings.h) */
bool proj_save_setup(uint8_t pattern);
int  proj_load_setup(uint8_t *pattern);             /* 1 = loaded, 0 = none: the setup's defaults */
bool proj_save_global(void);
bool proj_load_global(void);                        /* the device-wide settings, if saved */
uint32_t proj_setup_crc(uint8_t pattern);           /* changes when the setup record would change */
uint32_t proj_global_crc(void);

bool proj_make_room(uint32_t need);                 /* clean up until `need` bytes are free (erases: stalls) */

/* backup (backup.c): the stored records and patterns, out and back in */
typedef struct { pat_meta_t m; uint16_t length; uint8_t layer; uint16_t nev; uint32_t bytes, crc; } pat_info_t;
int  proj_record_get(uint8_t type, uint8_t *out, int max);  /* REC_GLOBAL / REC_SETUP: bytes, 0 = none, -1 = too big */
int  proj_record_put(uint8_t type, const uint8_t *in, int len);   /* 1 ok, 0 no room, -1 not readable; len 0 deletes */
bool proj_pattern_info(uint8_t pat, uint8_t copy, pat_info_t *info);   /* false = empty */
int  proj_pattern_read(uint8_t pat, uint8_t copy, uint32_t off, uint8_t *out, int n);   /* bytes read, -1 = damaged */
uint8_t *proj_blob(void);                           /* the save buffer, free (a running save is finished first) */
uint32_t proj_blob_size(void);
int  proj_pattern_put(uint8_t pat, uint8_t copy, const pat_info_t *info);   /* events from proj_blob(): 1 ok, 0 no room, -1 bad */
