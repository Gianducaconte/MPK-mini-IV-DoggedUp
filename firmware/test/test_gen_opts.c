/* MPK mini IV DoggedUp: host test of the generator options (core/gen.c gen_generate_opts). For every combination of
 * voices, note length, density, register and rhythm, over several seeds and loop lengths: every note-on has its
 * note-off, notes stay in MIDI range, a mono or poly part never overlaps itself, and mono plays one note at a time.
 * (Chords + melody, the mk3 mode, can put a melody note on a held chord tone: same as the mk3, not checked.) */
#include "gen.h"
#include "packs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static theory_cfg_t T;
static int chord_fn(int pad, uint8_t *out) { char nm[16]; return scale_chord(SC_MINOR, 9, pad % 7, F_TRI, VOICE_SMOOTH, out, nm); }
static void sink(uint8_t ch, uint8_t n, uint8_t v, void *c) { (void)ch; (void)n; (void)v; (void)c; }
static looper_t L;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 20) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

int main(void)
{
    T.root = 9; T.scale = SC_MINOR; T.keymap = KEYMAP_SPREAD;
    static const uint16_t LENS[] = { LOOP_BAR / 2, LOOP_BAR, 2 * LOOP_BAR, 4 * LOOP_BAR, 8 * LOOP_BAR };
    int runs = 0;
    for (int voices = 0; voices < GEN_VOICES_COUNT; voices++)
    for (int length = 0; length <= 100; length += 25)
    for (int density = 0; density <= 100; density += 25)
    for (int reg = -2; reg <= 2; reg += 2)
    for (int rhythm = 0; rhythm < GEN_RHYTHM_COUNT; rhythm++)
    for (unsigned li = 0; li < sizeof LENS / sizeof LENS[0]; li++)
    for (uint32_t seed = 1; seed < 4; seed++) {
        gen_opts_t o = { (uint8_t)voices, (uint8_t)length, (uint8_t)density, (int8_t)reg, (uint8_t)rhythm };
        looper_init(&L, sink, NULL);
        looper_set_length(&L, LENS[li]);
        gen_generate_opts(&L, &T, chord_fn, 3, seed * 2654435761u, &o);
        runs++;
        int ons = 0, maxchord = 0;
        /* walk the loop in time order (twice round) and track each note's state */
        static uint8_t active[128];
        memset(active, 0, sizeof active);
        for (int pass = 0; pass < 2; pass++)
            for (uint32_t pos = 0; pos < L.length; pos++) {
                for (int k = 0; k < 2; k++)                          /* offs before ons at the same position */
                    for (int i = 0; i < L.n; i++) {
                        loop_ev_t *e = &L.ev[i];
                        if (e->pos != pos || (k == 0) != (e->vel == 0)) continue;
                        CHECK(e->note <= 127, "note out of range");
                        if (e->vel) { if (pass == 1 && voices != GEN_CHORDS_MELODY) CHECK(!active[e->note], "note %d overlaps itself (opts %d/%d/%d/%d/%d)", e->note, voices, length, density, reg, rhythm); active[e->note] = 1; ons += pass == 0; }
                        else active[e->note] = 0;
                    }
                if (pass == 0) { int c = 0; for (int n = 0; n < 128; n++) c += active[n]; if (c > maxchord) maxchord = c; }
            }
        int offs = 0; for (int i = 0; i < L.n; i++) offs += L.ev[i].vel == 0;
        CHECK(ons == offs, "%d note-ons but %d note-offs", ons, offs);
        CHECK(ons > 0, "nothing generated (opts %d/%d/%d/%d/%d len %u)", voices, length, density, reg, rhythm, L.length);
        if (voices == GEN_MONO) CHECK(maxchord <= 1, "mono part plays %d notes at once", maxchord);
    }
    printf("%d generator option runs, %s\n", runs, fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
