/* MPK mini IV DoggedUp: record store in flash (projects, patterns, settings). Hardware independent: the flash is
 * reached through store_flash_t, so the host test (test/test_store.c) runs it on a simulated flash with power cuts.
 *
 * Layout: a ring of 2 KiB sectors. Records are appended; each is 6 header words + payload:
 *   w0 commit marker, programmed LAST        w1 type | project << 8 | item << 16 | chunk << 24
 *   w2 sequence number (new on every write)  w3 payload bytes (programmed FIRST, so a cut record can be stepped over)
 *   w4 save id (pattern chunks + header)     w5 CRC-32 of w1-w4 and the payload
 * A record counts only if its marker and CRC are right, so a power cut at any point leaves every key either at its old
 * record or at its new one. The newest record of a key wins. A pattern is chunk records plus a header record written
 * last; all of them carry the save's id (never reused), so a cut before the header keeps the old pattern whole and a
 * cut save's chunks are never mistaken for a later save's. A record of 0 bytes deletes its key.
 * Space comes back by copying the still-current records out of the oldest sector and erasing it (store_gc_step: an
 * erase stalls the CPU for milliseconds, so the caller runs it only when nothing is playing). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define STORE_SECTOR_BYTES 2048u
#define STORE_SECTOR_WORDS (STORE_SECTOR_BYTES / 4u)
#define STORE_HDR_WORDS    6u
#define STORE_REC_OVERHEAD (STORE_HDR_WORDS * 4u)              /* bytes a record costs on top of its payload */
#define STORE_MAX_SECTORS  48
#define STORE_MAX_PAYLOAD  ((STORE_SECTOR_WORDS - STORE_HDR_WORDS) * 4u)   /* 2024 bytes: a record never spans sectors */
#define STORE_CHUNK_MAX    1000u                                /* pattern chunks: small, so copies waste little at sector ends */
#ifndef STORE_PROJECTS
#define STORE_PROJECTS     2                                    /* 0 = device settings, 1 = the set of 16 patterns */
#endif
#define STORE_ITEMS        33                                   /* 0 = setup, 1..16 = saved patterns, 17..32 = working copies */

enum { REC_GLOBAL = 1, REC_SETUP = 2, REC_PAT_HDR = 3, REC_PAT_CHUNK = 4 };

typedef struct {
    int n;                                           /* sectors */
    uint32_t addr[STORE_MAX_SECTORS];                /* sector base addresses, in ring order */
    const volatile uint32_t *(*map)(uint32_t addr);  /* read access to an address */
    bool (*program)(uint32_t addr, uint32_t word);   /* program one erased word (false = failed) */
    bool (*erase)(uint32_t sector_addr);             /* erase one sector (false = failed) */
} store_flash_t;

void store_init(const store_flash_t *f);            /* scan everything, rebuild the index */

/* newest record of a key (GLOBAL: proj 0 item 0; SETUP: proj 1 item 0; PAT_HDR: proj 1 item 1-32). NULL if none or deleted.
 * *len = payload bytes, *sid = its save id */
const uint8_t *store_find(uint8_t type, uint8_t proj, uint8_t item, uint16_t *len, uint32_t *sid);
const uint8_t *store_find_chunk(uint8_t proj, uint8_t item, uint32_t sid, uint8_t chunk, uint16_t *len);

/* A pattern save: take a new id (its chunks are kept safe from cleanup until store_end_save), write the chunks, then
 * the header with the same id. One save at a time. */
uint32_t store_new_sid(void);
void     store_end_save(void);

/* write a record in one go (small records). false = no room (cleanup needed) or a flash error */
bool store_put(uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid, const void *data, uint16_t len);

/* write a record a few words at a time, so a long save never blocks for long: begin (header), then feed until done */
typedef struct {
    bool active;
    uint32_t base;                                   /* virtual word address of w0 */
    uint32_t len, done;                              /* payload bytes, bytes written */
    uint32_t crc;
} store_writer_t;
bool store_begin(store_writer_t *w, uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid,
                 const void *data, uint16_t len);   /* data is read again by store_feed: keep it unchanged */
int  store_feed(store_writer_t *w, const void *data, int max_words);   /* 1 = committed, 0 = more to do, -1 = failed */

uint32_t store_room(void);                          /* payload bytes that fit in the current sector without moving on */
uint32_t store_free_bytes(void);                    /* bytes writable now without a cleanup (records' own cost included) */
bool     store_gc_useful(void);                     /* at least a sector's worth of old data could be reclaimed */
bool     store_gc_step(void);                       /* reclaim the oldest sector (one erase); false = nothing done */
uint32_t store_used_bytes(void);                    /* current data, record overhead included */
uint32_t store_capacity_bytes(void);
void     store_usage(uint32_t per_project[STORE_PROJECTS]);   /* current data of each project (0 = global) */
uint32_t store_crc32(const void *data, uint32_t len);
uint32_t store_crc32_update(uint32_t crc, const void *data, uint32_t len);   /* start with 0xFFFFFFFF, end with ~ */
