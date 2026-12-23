/* MPK mini IV DoggedUp: internal flash, data region only. Every write and erase is checked against the region below;
 * anything else (Akai's bootloader and its copy, this firmware, the app-valid sector 0x38800-0x38FFF, the unit's
 * serials and wheel calibration at 0x3F000-0x3FFFF) is refused. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "store.h"

#define FLASH_DATA_A0 0x0802A000u                    /* 0x2A000-0x387FF: 29 sectors after the app (app <= 120 KiB) */
#define FLASH_DATA_A1 0x08038800u
#define FLASH_DATA_B0 0x08039000u                    /* 0x39000-0x3EFFF: 12 sectors */
#define FLASH_DATA_B1 0x0803F000u

bool flash_in_data(uint32_t addr);
bool flash_program_word(uint32_t addr, uint32_t word);   /* an erased, word-aligned address in the data region */
bool flash_erase_sector(uint32_t addr);                  /* a 2 KiB sector start in the data region */
extern const store_flash_t FLASH_STORE;                  /* the data region as the record store's ring */
