/* MPK mini IV DoggedUp: internal flash, data region only (flash.h). Program and erase the AT32 way: unlock with the two
 * keys, set FPRGM (or SECERS + address + ERSTR), wait for the busy flag, check the error flags, lock again. The CPU
 * stalls on flash reads while the flash is busy, so these return when the work is done. */
#include "flash.h"
#include "at32f402_405.h"

#define CTRL_FPRGM  (1u << 0)
#define CTRL_SECERS (1u << 1)
#define CTRL_ERSTR  (1u << 6)
#define CTRL_OPLK   (1u << 7)
#define STS_ALL     (FLASH_ODF_FLAG | FLASH_PRGMERR_FLAG | FLASH_EPPERR_FLAG)

bool flash_in_data(uint32_t a) { return (a >= FLASH_DATA_A0 && a < FLASH_DATA_A1) || (a >= FLASH_DATA_B0 && a < FLASH_DATA_B1); }

static bool idle(void)
{
    for (uint32_t t = 0; FLASH->sts & FLASH_OBF_FLAG; ) if (++t > 50000000u) return false;
    return true;
}
static bool fl_open(void)
{
    if (FLASH->ctrl & CTRL_OPLK) { FLASH->unlock = FLASH_UNLOCK_KEY1; FLASH->unlock = FLASH_UNLOCK_KEY2; }
    if (!idle() || (FLASH->ctrl & CTRL_OPLK)) return false;
    FLASH->sts = STS_ALL;                            /* clear what an earlier operation left */
    return true;
}
static bool fl_close(uint32_t clear_bits)
{
    bool ok = idle();
    FLASH->ctrl &= ~clear_bits;
    uint32_t st = FLASH->sts;
    FLASH->sts = STS_ALL;
    FLASH->ctrl |= CTRL_OPLK;
    return ok && !(st & (FLASH_PRGMERR_FLAG | FLASH_EPPERR_FLAG));
}

bool flash_program_word(uint32_t a, uint32_t word)
{
    if (!flash_in_data(a) || (a & 3u) || *(volatile uint32_t *)a != 0xFFFFFFFFu) return false;
    if (!fl_open()) { FLASH->ctrl |= CTRL_OPLK; return false; }
    FLASH->ctrl |= CTRL_FPRGM;
    *(volatile uint32_t *)a = word;
    return fl_close(CTRL_FPRGM) && *(volatile uint32_t *)a == word;
}

bool flash_erase_sector(uint32_t a)
{
    if (!flash_in_data(a) || (a & (STORE_SECTOR_BYTES - 1u))) return false;
    if (!fl_open()) { FLASH->ctrl |= CTRL_OPLK; return false; }
    FLASH->ctrl |= CTRL_SECERS;
    FLASH->addr = a;
    FLASH->ctrl |= CTRL_ERSTR;
    return fl_close(CTRL_SECERS | CTRL_ERSTR);
}

static const volatile uint32_t *map(uint32_t a) { return (const volatile uint32_t *)a; }

#define SEC(base, i) ((base) + (i) * STORE_SECTOR_BYTES)
const store_flash_t FLASH_STORE = {
    .n = 45,
    .addr = {
        SEC(FLASH_DATA_A0, 0),  SEC(FLASH_DATA_A0, 1),  SEC(FLASH_DATA_A0, 2),  SEC(FLASH_DATA_A0, 3),
        SEC(FLASH_DATA_A0, 4),  SEC(FLASH_DATA_A0, 5),  SEC(FLASH_DATA_A0, 6),  SEC(FLASH_DATA_A0, 7),
        SEC(FLASH_DATA_A0, 8),  SEC(FLASH_DATA_A0, 9),  SEC(FLASH_DATA_A0, 10), SEC(FLASH_DATA_A0, 11),
        SEC(FLASH_DATA_A0, 12), SEC(FLASH_DATA_A0, 13), SEC(FLASH_DATA_A0, 14), SEC(FLASH_DATA_A0, 15),
        SEC(FLASH_DATA_A0, 16), SEC(FLASH_DATA_A0, 17), SEC(FLASH_DATA_A0, 18), SEC(FLASH_DATA_A0, 19),
        SEC(FLASH_DATA_A0, 20), SEC(FLASH_DATA_A0, 21), SEC(FLASH_DATA_A0, 22), SEC(FLASH_DATA_A0, 23),
        SEC(FLASH_DATA_A0, 24), SEC(FLASH_DATA_A0, 25), SEC(FLASH_DATA_A0, 26), SEC(FLASH_DATA_A0, 27),
        SEC(FLASH_DATA_A0, 28), SEC(FLASH_DATA_A0, 29), SEC(FLASH_DATA_A0, 30), SEC(FLASH_DATA_A0, 31),
        SEC(FLASH_DATA_A0, 32),
        SEC(FLASH_DATA_B0, 0),  SEC(FLASH_DATA_B0, 1),  SEC(FLASH_DATA_B0, 2),  SEC(FLASH_DATA_B0, 3),
        SEC(FLASH_DATA_B0, 4),  SEC(FLASH_DATA_B0, 5),  SEC(FLASH_DATA_B0, 6),  SEC(FLASH_DATA_B0, 7),
        SEC(FLASH_DATA_B0, 8),  SEC(FLASH_DATA_B0, 9),  SEC(FLASH_DATA_B0, 10), SEC(FLASH_DATA_B0, 11),
    },
    .map = map, .program = flash_program_word, .erase = flash_erase_sector,
};
_Static_assert(FLASH_DATA_A0 + 33u * STORE_SECTOR_BYTES == FLASH_DATA_A1, "region A is 33 sectors");
_Static_assert(FLASH_DATA_B0 + 12u * STORE_SECTOR_BYTES == FLASH_DATA_B1, "region B is 12 sectors");
_Static_assert(FLASH_DATA_A1 == 0x08038800u && FLASH_DATA_B0 == 0x08039000u, "never the app-valid sector 0x38800");
_Static_assert(FLASH_DATA_B1 <= 0x0803F000u, "never the unit's own pages 0x3F000-0x3FFFF");
