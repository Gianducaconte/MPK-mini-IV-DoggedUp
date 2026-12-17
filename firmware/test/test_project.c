/* MPK mini IV DoggedUp: host test of projects and patterns (src/project.c) on the simulated flash.
 * Random loops (up to 2500 events, some hidden by undo) are saved a few words at a time and loaded back: same events
 * in the same order, same passes, same sound and bars; hidden ones left out. Loading a pattern while its save is still
 * being written reads the RAM copy. Power cuts during a save leave the pattern old or new, never mixed. Empty saves
 * delete. Project and device settings come back where they belong, and save-as copies all 16 patterns. */
#include "simflash.h"
#include "project.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 25) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)
static uint32_t rs = 7;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static void sink(uint8_t ch, uint8_t n, uint8_t v, void *c) { (void)ch; (void)n; (void)v; (void)c; }

static looper_t A, B;
static void random_loop(looper_t *l, int maxn)
{
    looper_init(l, sink, NULL);
    static const uint16_t LENS[] = { LOOP_BAR / 2, LOOP_BAR, 2 * LOOP_BAR, 4 * LOOP_BAR, 8 * LOOP_BAR, 16 * LOOP_BAR };
    looper_set_length(l, LENS[rnd() % 6]);
    int n = maxn ? (int)(rnd() % (uint32_t)(maxn + 1)) : 0;
    for (int i = 0; i < n; i++) {
        loop_ev_t e = { (uint16_t)(rnd() % l->length), (uint8_t)(rnd() & 127), (uint8_t)(rnd() & 127),
                        (uint8_t)(rnd() & 15), (uint8_t)(1 + rnd() % 255) };
        if (rnd() % 10 == 0) { e.ch |= LOOP_HIDDEN; l->hidden++; }
        l->ev[l->n++] = e;
    }
}
static int visible(const looper_t *l) { int k = 0; for (int i = 0; i < l->n; i++) if (looper_ev_visible(&l->ev[i])) k++; return k; }
static bool same_loop(const looper_t *src, const looper_t *got)   /* got = what loading src's save gave */
{
    int j = 0;
    for (int i = 0; i < src->n; i++) {
        const loop_ev_t *e = &src->ev[i];
        if (!looper_ev_visible(e)) continue;
        if (j >= got->n) return false;
        const loop_ev_t *g = &got->ev[j++];
        if (g->pos != e->pos || g->note != e->note || g->vel != e->vel || g->ch != e->ch || g->layer != e->layer) return false;
    }
    return j == got->n && got->hidden == 0;
}
static pat_meta_t random_meta(void)
{
    pat_meta_t m = { (uint8_t)(rnd() % 12), (uint8_t)(rnd() % 100), (uint8_t)(rnd() % 4), (uint8_t)(rnd() % 4), (uint8_t)(rnd() % 6) };
    return m;
}
static bool same_meta(pat_meta_t a, pat_meta_t b) { return !memcmp(&a, &b, sizeof a); }

static bool save_all(uint8_t p, uint8_t pat, const looper_t *l, const pat_meta_t *m)   /* save, cleaning up if needed */
{
    int r = proj_pattern_save(p, pat, l, m);
    if (r == 0) { proj_make_room(proj_pattern_need(l)); r = proj_pattern_save(p, pat, l, m); }
    if (r <= 0) return false;
    while (proj_busy()) if (proj_poll(1 + (int)(rnd() % 64)) < 0) return false;
    return true;
}

/* model of what each pattern of projects 1-3 holds */
#define NP 3
static looper_t *model[NP + 1][PATTERNS];
static pat_meta_t model_m[NP + 1][PATTERNS];
static void model_set(int p, int pat, const looper_t *l, pat_meta_t m)
{
    if (!visible(l)) { free(model[p][pat]); model[p][pat] = NULL; return; }
    if (!model[p][pat]) model[p][pat] = malloc(sizeof(looper_t));
    *model[p][pat] = *l; model_m[p][pat] = m;
}
static void check_pattern(int p, int pat, const char *when)
{
    pat_meta_t m = { 0 };
    int r = proj_pattern_load((uint8_t)p, (uint8_t)pat, &B, &m);
    if (!model[p][pat]) CHECK(r == 0 && B.n == 0, "%s: %d.%d should be empty (r %d, n %d)", when, p, pat + 1, r, B.n);
    else CHECK(r == 1 && same_loop(model[p][pat], &B) && same_meta(m, model_m[p][pat]), "%s: %d.%d differs (r %d)", when, p, pat + 1, r);
}
static void check_all(const char *when) { for (int p = 1; p <= NP; p++) for (int i = 0; i < PATTERNS; i++) check_pattern(p, i, when); }

int main(void)
{
    sim_setup();
    proj_init(&SIMF);
    looper_init(&B, sink, NULL);

    /* 1. round trips, every size, small write steps; and loading while the save is still being written */
    for (int t = 0; t < 300; t++) {
        random_loop(&A, t % 10 == 0 ? LOOP_MAX_EVENTS : 400);
        pat_meta_t m = random_meta(), got;
        int r = proj_pattern_save(1, 0, &A, &m);
        if (r == 0) { proj_make_room(proj_pattern_need(&A)); r = proj_pattern_save(1, 0, &A, &m); }
        CHECK(r == 1, "round trip %d: save refused", t);
        if (proj_busy()) {                            /* mid-save: the load reads the RAM copy */
            proj_poll(10);
            int lr = proj_pattern_load(1, 0, &B, &got);
            CHECK(lr == 1 && same_loop(&A, &B) && same_meta(got, m), "round trip %d: load during the save", t);
        }
        while (proj_busy()) CHECK(proj_poll(1 + (int)(rnd() % 50)) >= 0, "round trip %d: save failed", t);
        int lr = proj_pattern_load(1, 0, &B, &got);
        if (visible(&A)) CHECK(lr == 1 && same_loop(&A, &B) && same_meta(got, m), "round trip %d: %d events back as %d (r %d)", t, visible(&A), B.n, lr);
        else CHECK(lr == 0 && B.n == 0, "round trip %d: empty save should read empty", t);
        if (visible(&A)) {
            uint8_t ml = 0; for (int i = 0; i < A.n; i++) if (looper_ev_visible(&A.ev[i]) && A.ev[i].layer > ml) ml = A.ev[i].layer;
            CHECK(B.layer == ml, "round trip %d: next pass %d, want %d", t, B.layer, ml);
        }
    }
    proj_pattern_save(1, 0, &(looper_t){ 0 }, &(pat_meta_t){ 0 });   /* empty: deletes */
    CHECK(!proj_pattern_exists(1, 0), "an empty save deletes the pattern");

    /* 2. many patterns in 3 projects, with power cuts during saves and cleanups */
    long cuts = 0, saves = 0;
    for (int t = 0; t < 4000; t++) {
        static int p, pat; static looper_t *old; static pat_meta_t m;
        p = 1 + (int)(rnd() % NP); pat = (int)(rnd() % PATTERNS);
        random_loop(&A, rnd() % 4 == 0 ? 1200 : 150);
        if (rnd() % 8 == 0) A.n = A.hidden = 0;       /* empty: delete */
        m = random_meta();
        old = model[p][pat];
        sim_budget = rnd() % 3 == 0 ? (long)(rnd() % 2000) : -1;
        if (setjmp(sim_cut)) {                        /* power off and on */
            sim_budget = -1; cuts++;
            proj_init(&SIMF);
            pat_meta_t gm; int r = proj_pattern_load((uint8_t)p, (uint8_t)pat, &B, &gm);
            bool is_old = old ? (r == 1 && same_loop(old, &B) && same_meta(gm, model_m[p][pat])) : r == 0;
            bool is_new = visible(&A) ? (r == 1 && same_loop(&A, &B) && same_meta(gm, m)) : r == 0;
            CHECK(is_old || is_new, "cut: pattern %d.%d is neither old nor new (r %d)", p, pat + 1, r);
            if (is_new && !is_old) model_set(p, pat, &A, m);
            check_all("after a cut");
            continue;
        }
        bool ok = save_all((uint8_t)p, (uint8_t)pat, &A, &m);
        sim_budget = -1;
        CHECK(ok, "save %d.%d refused at %u of %u bytes", p, pat + 1, (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
        if (ok) { model_set(p, pat, &A, m); saves++; }
        if (t % 250 == 0) check_all("running");
    }
    check_all("end of part 2");
    proj_init(&SIMF); check_all("restarted");

    /* 3. save-as: copy project 1 to 4 (4 had other patterns: they must go) */
    random_loop(&A, 300); pat_meta_t m4 = random_meta();
    CHECK(save_all(4, 5, &A, &m4) && proj_pattern_exists(4, 5), "project 4 pattern 6");
    proj_make_room(store_used_bytes() / 2);
    CHECK(proj_copy_patterns(1, 4), "copy project 1 to 4");
    for (int i = 0; i < PATTERNS; i++) {
        pat_meta_t ma, mb; looper_init(&A, sink, NULL);
        int ra = proj_pattern_load(1, (uint8_t)i, &A, &ma), rb = proj_pattern_load(4, (uint8_t)i, &B, &mb);
        CHECK(ra == rb && (ra != 1 || (same_loop(&A, &B) && same_meta(ma, mb))), "copy: pattern %d differs", i + 1);
    }
    CHECK(proj_pattern_mask(1) == proj_pattern_mask(4), "copy: same patterns stored (%04x / %04x)", proj_pattern_mask(1), proj_pattern_mask(4));

    /* 4. settings: project fields per project, device fields across projects, pattern fields left to the pattern */
    settings_defaults();
    S.bpm = 97; S.track_ch[3] = 9; S.arp_rate = 6; S.gen[2].density = 77;      /* project */
    S.keymap = 1; S.vel_curve = 2; S.clk_out_ppqn = 3;                        /* device */
    S.root = 5; S.loop_len = 4;                                               /* pattern */
    CHECK(proj_save_project(2, 7, 0x0F0F), "save project 2");
    CHECK(proj_save_global(2), "save global");
    uint32_t pc = proj_project_crc(7, 0x0F0F), gc = proj_global_crc(2);
    S.bpm = 120; S.track_ch[3] = 3; S.arp_rate = 1; S.gen[2].density = 10; S.keymap = 2; S.root = 9; S.loop_len = 1;
    CHECK(proj_project_crc(7, 0x0F0F) != pc, "project change shows");
    uint8_t pat = 0; uint16_t evo = 0;
    CHECK(proj_load_project(2, &pat, &evo) == 1, "load project 2");
    CHECK(S.bpm == 97 && S.track_ch[3] == 9 && S.arp_rate == 6 && S.gen[2].density == 77 && pat == 7 && evo == 0x0F0F,
          "project 2 settings back");
    CHECK(S.keymap == 2 && S.root == 9 && S.loop_len == 1, "project load keeps device and pattern settings");
    S.keymap = 1;
    CHECK(proj_project_crc(7, 0x0F0F) == pc, "project unchanged after load: same crc");
    CHECK(proj_load_project(55, &pat, &evo) == 0 && S.bpm == 120 && S.track_ch[3] == 3 && S.keymap == 1 && pat == 0,
          "new project: project defaults, device settings kept");
    S.keymap = 0; S.vel_curve = 0; S.clk_out_ppqn = 0;
    uint8_t proj = 1;
    proj_init(&SIMF);
    CHECK(proj_load_global(&proj) && proj == 2 && S.keymap == 1 && S.vel_curve == 2 && S.clk_out_ppqn == 3, "device settings back");
    CHECK(proj_global_crc(2) == gc, "global unchanged after load: same crc");

    printf("project: 300 round trips, %ld pattern saves, %ld power cuts, %lu erases, %u of %u bytes in use\n",
           saves, cuts, sim_erases, (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
    if (fails) { printf("project: %d FAILURES\n", fails); return 1; }
    printf("project: all checks passed\n");
    return 0;
}
