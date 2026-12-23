/* MPK mini IV DoggedUp: a simulated data flash for the host tests, with power cuts. Address = sector << 16 | offset.
 * Programming only clears bits and refuses a word that isn't erased (as the real driver does). sim_budget counts the
 * program and erase operations still allowed; when it reaches 0 the next one is cut: a word comes out partly
 * programmed (or not at all), a sector partly erased, and the test jumps back to its setjmp (the "power off"). */
#pragma once
#include "store.h"
#include <setjmp.h>
#include <string.h>

#define SIM_SECTORS 41                               /* as many as the device has (src/flash.c) */
static uint32_t SIM[SIM_SECTORS][STORE_SECTOR_WORDS];
static long sim_budget = -1;                         /* -1 = no cut */
static jmp_buf sim_cut;
static unsigned long sim_ops, sim_erases, sim_cuts;
static uint32_t sim_seed = 12345;
static uint32_t srnd(void) { sim_seed ^= sim_seed << 13; sim_seed ^= sim_seed >> 17; sim_seed ^= sim_seed << 5; return sim_seed; }

static uint32_t *sim_word(uint32_t a) { return &SIM[a >> 16][(a & 0xFFFFu) / 4u]; }
static const volatile uint32_t *sim_map(uint32_t a) { return sim_word(a); }
static bool sim_program(uint32_t a, uint32_t w)
{
    uint32_t *p = sim_word(a);
    if (*p != 0xFFFFFFFFu) return false;
    sim_ops++;
    if (sim_budget == 0) {
        uint32_t r = srnd() % 3;
        if (r == 1) *p = w | (srnd() & ~w);          /* some of the bits got there */
        else if (r == 2) *p = w;                      /* all of them, but the cut came before the CPU saw it */
        sim_cuts++; sim_budget = -1;
        longjmp(sim_cut, 1);
    }
    if (sim_budget > 0) sim_budget--;
    *p = w;
    return true;
}
static bool sim_erase(uint32_t a)
{
    uint32_t *s = SIM[a >> 16];
    sim_ops++; sim_erases++;
    if (sim_budget == 0) {
        for (uint32_t i = 0; i < STORE_SECTOR_WORDS; i++) {
            uint32_t r = srnd() % 4;
            if (r == 0) s[i] = 0xFFFFFFFFu; else if (r == 1) s[i] |= srnd();   /* erase raises bits to 1 */
        }
        sim_cuts++; sim_budget = -1;
        longjmp(sim_cut, 1);
    }
    if (sim_budget > 0) sim_budget--;
    for (uint32_t i = 0; i < STORE_SECTOR_WORDS; i++) s[i] = 0xFFFFFFFFu;
    return true;
}
static store_flash_t SIMF;
static void sim_setup(void)
{
    memset(SIM, 0xFF, sizeof SIM);
    SIMF.n = SIM_SECTORS; SIMF.map = sim_map; SIMF.program = sim_program; SIMF.erase = sim_erase;
    for (int i = 0; i < SIM_SECTORS; i++) SIMF.addr[i] = (uint32_t)i << 16;
}
