/* MPK mini IV DoggedUp: the keyboard's storage and set backup on the computer, for tools/test_patterns.py.
 * The real backup.c, project.c, store.c and settings.c run on the simulated flash; requests come in on stdin, one
 * command per line, and every command ends with a line "OK":
 *   S <hex>               a SysEx message to the keyboard; its reply comes back as "R <hex>"
 *   FILL <seed> <count>   that many random pattern copies (saved or working, every size), a random setup and device settings
 *   WIPE                  erase the data region, as a firmware update does
 *   TIME <ms>             let time pass (a restore left hanging ends after 30 s)
 *   STATE                 everything stored, one line each: "G <hex>", "S <hex>", "A <pat> <copy> <info> <crc>"
 *   CUR                   "C <pattern> <restores ended> <restores stopped>"
 *   SETUP                 load the setup: "L <found> <T1 channel> <pattern>"
 *   PAT <p> <c>           load copy c of pattern p: "P <result> <tempo> <events> <echo>"
 *   QUIT */
#include "simflash.h"
#include "project.h"
#include "settings.h"
#include "backup.h"
#include <stdio.h>
#include <stdlib.h>

static uint8_t cur_pattern;
static int restores_ended, restores_stopped;
void app_backup_flush(void) {}
void app_backup_begin(void) {}
void app_backup_end(bool ok)
{
    if (ok) restores_ended++; else restores_stopped++;
    uint8_t pat = 0;
    proj_load_global();
    proj_load_setup(&pat);
    cur_pattern = pat;
}
uint8_t app_current_pattern(void) { return cur_pattern; }
const char *app_version(void) { return "00.14"; }

static void send(const uint8_t *m, int n) { printf("R "); for (int i = 0; i < n; i++) printf("%02x", m[i]); printf("\n"); }

static uint32_t rs = 1;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static void sink(uint8_t ch, uint8_t n, uint8_t v, void *c) { (void)ch; (void)n; (void)v; (void)c; }
static looper_t L;

static void fill(uint32_t seed, int count)
{
    rs = seed * 2654435761u | 1u;
    for (int k = 0; k < count; k++) {
        looper_init(&L, sink, NULL);
        looper_set_length(&L, (uint16_t)(LOOP_BAR / 2 << (rnd() % 6)));
        int n = rnd() % 7 == 0 ? (int)(rnd() % 1500) : (int)(1 + rnd() % 300);
        for (int i = 0; i < n; i++) {
            loop_ev_t e = { (uint16_t)(rnd() % L.length), (uint8_t)(rnd() & 127), (uint8_t)(rnd() & 127), (uint8_t)(rnd() & 15), (uint8_t)(1 + rnd() % 255) };
            L.ev[L.n++] = e;
        }
        settings_defaults();
        S.root = (uint8_t)(rnd() % 12); S.sound = (uint8_t)(rnd() % 100); S.voicing = (uint8_t)(rnd() % 4);
        S.scale_chords = (uint8_t)(rnd() % 4); S.loop_len = (uint8_t)(rnd() % 6); S.bpm = (uint16_t)(60 + rnd() % 140);
        S.fx_echo = (uint8_t)(rnd() % 8); S.fx_gate = (uint8_t)(rnd() % 9);
        pat_meta_t m; proj_meta_take(&m, (uint16_t)rnd());
        uint8_t pat = (uint8_t)(rnd() % PATTERNS), copy = (uint8_t)(rnd() % 3 == 0 ? PAT_WORK : PAT_SAVED);
        int r = proj_pattern_save(pat, copy, &L, &m);
        if (r == 0 && proj_make_room(proj_pattern_need(&L))) r = proj_pattern_save(pat, copy, &L, &m);
        proj_finish();
    }
    settings_defaults();
    S.arp_rate = (uint8_t)(rnd() % 8); S.fx_echo = (uint8_t)(rnd() % 8);
    for (int t = 0; t < TRACKS; t++) { S.track_ch[t] = (uint8_t)(rnd() % 17); S.gen[t].density = (uint8_t)(rnd() % 101); S.gen_mut[t] = (uint8_t)(5 + rnd() % 56); }
    cur_pattern = (uint8_t)(rnd() % PATTERNS);
    proj_save_setup(cur_pattern);
    S.keymap = (uint8_t)(rnd() % 3); S.vel_curve = (uint8_t)(rnd() % 4); S.clk_out_ppqn = (uint8_t)(rnd() % 4);
    proj_save_global();
}

static void hex(const uint8_t *b, int n) { for (int i = 0; i < n; i++) printf("%02x", b[i]); }
static void state(void)
{
    static uint8_t b[1024];
    int n = proj_record_get(REC_GLOBAL, b, sizeof b);
    if (n > 0) { printf("G "); hex(b, n); printf("\n"); }
    n = proj_record_get(REC_SETUP, b, sizeof b);
    if (n > 0) { printf("S "); hex(b, n); printf("\n"); }
    for (int i = 0; i < PATTERNS; i++) for (int c = 0; c < 2; c++) {
        pat_info_t in;
        if (!proj_pattern_info((uint8_t)i, (uint8_t)c, &in)) continue;
        static uint8_t ev[LOOP_MAX_EVENTS * 5];
        int got = proj_pattern_read((uint8_t)i, (uint8_t)c, 0, ev, (int)in.bytes);
        printf("A %d %d %u.%u.%u.%04x.", i, c, in.length, in.layer, in.nev, in.m.evolve); hex(in.m.s, in.m.len);
        printf(" %08x %d\n", (unsigned)store_crc32(ev, got > 0 ? (uint32_t)got : 0), got == (int)in.bytes);
    }
}

int main(void)
{
    sim_setup();
    proj_init(&SIMF);
    backup_init(send);
    static char line[4096];
    static uint8_t m[BACKUP_MAX_SYSEX + 64];
    uint32_t now = 0;
    while (fgets(line, sizeof line, stdin)) {
        if (!strncmp(line, "S ", 2)) {
            int n = 0;
            for (char *c = line + 2; c[0] && c[1] && c[0] != '\n' && n < (int)sizeof m; c += 2) { unsigned v; sscanf(c, "%2x", &v); m[n++] = (uint8_t)v; }
            backup_sysex(m, n, now);
        } else if (!strncmp(line, "FILL ", 5)) { unsigned seed; int count; sscanf(line + 5, "%u %d", &seed, &count); fill(seed, count); }
        else if (!strncmp(line, "WIPE", 4)) { sim_setup(); proj_init(&SIMF); cur_pattern = 0; }
        else if (!strncmp(line, "TIME ", 5)) { now += (uint32_t)atol(line + 5); backup_poll(now); }
        else if (!strncmp(line, "STATE", 5)) state();
        else if (!strncmp(line, "SETUP", 5)) {
            uint8_t pat; int r = proj_load_setup(&pat);
            printf("L %d %u %u\n", r, S.track_ch[0], pat);
        } else if (!strncmp(line, "PAT ", 4)) {
            int p = 0, c = 0; sscanf(line + 4, "%d %d", &p, &c);
            pat_meta_t pm; int r = proj_pattern_load((uint8_t)p, (uint8_t)c, &L, &pm);
            if (r > 0) proj_meta_apply(&pm);
            printf("P %d %u %u %u\n", r, r > 0 ? S.bpm : 0, L.n, r > 0 ? S.fx_echo : 0);
        }
        else if (!strncmp(line, "CUR", 3)) printf("C %d %d %d\n", cur_pattern, restores_ended, restores_stopped);
        else if (!strncmp(line, "QUIT", 4)) break;
        printf("OK\n");
        fflush(stdout);
    }
    return 0;
}
