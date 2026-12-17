/* MPK mini IV DoggedUp: host test of the set of 16 patterns (src/project.c) on the simulated flash.
 * Random loops (up to 2500 events, some hidden by undo) are saved a few words at a time and loaded back: same events
 * in the same order, same passes, same settings (key, sound, bars, tempo, effects as numbered fields) and evolving
 * tracks; hidden ones left out. Each pattern's saved and working copies are kept apart. Loading a copy while its save
 * is still being written reads the RAM copy. Power cuts during a save leave the copy old or new, never mixed. Empty
 * saves and drops empty it. Settings a pattern lacks come back at their defaults. The setup and the device settings
 * come back where they belong. */
#include "simflash.h"
#include "project.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#define SETTINGS_PADDING 1                          /* the last byte: the struct is padded to an even size (bpm is uint16_t) */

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
static pat_meta_t random_meta(void)                  /* random pattern settings, taken the way the app takes them */
{
    settings_t keep = S;
    S.root = (uint8_t)(rnd() % 12); S.sound = (uint8_t)(rnd() % 100); S.voicing = (uint8_t)(rnd() % 4);
    S.scale_chords = (uint8_t)(rnd() % 4); S.loop_len = (uint8_t)(rnd() % 6); S.bpm = (uint16_t)(40 + rnd() % 261);
    S.fx_echo = (uint8_t)(rnd() % 8); S.fx_strum = (uint8_t)(rnd() % 61); S.fx_gate = (uint8_t)(rnd() % 9); S.fx_shift = (int8_t)(rnd() % 15 - 7);
    pat_meta_t m; proj_meta_take(&m, (uint16_t)rnd());
    S = keep;
    return m;
}
static bool same_meta(pat_meta_t a, pat_meta_t b) { return a.evolve == b.evolve && a.len == b.len && !memcmp(a.s, b.s, a.len); }

static bool save_all(uint8_t pat, uint8_t copy, const looper_t *l, const pat_meta_t *m)   /* save, cleaning up if needed */
{
    int r = proj_pattern_save(pat, copy, l, m);
    if (r == 0) { proj_make_room(proj_pattern_need(l)); r = proj_pattern_save(pat, copy, l, m); }
    if (r <= 0) return false;
    while (proj_busy()) if (proj_poll(1 + (int)(rnd() % 64)) < 0) return false;
    return true;
}

/* model of what each copy of the 16 patterns holds */
static looper_t *model[PATTERNS][2];
static pat_meta_t model_m[PATTERNS][2];
static void model_set(int pat, int copy, const looper_t *l, pat_meta_t m)
{
    if (!visible(l)) { free(model[pat][copy]); model[pat][copy] = NULL; return; }
    if (!model[pat][copy]) model[pat][copy] = malloc(sizeof(looper_t));
    *model[pat][copy] = *l; model_m[pat][copy] = m;
}
static void check_pattern(int pat, int copy, const char *when)
{
    pat_meta_t m; memset(&m, 0, sizeof m);
    int r = proj_pattern_load((uint8_t)pat, (uint8_t)copy, &B, &m);
    if (!model[pat][copy]) CHECK(r == 0 && B.n == 0, "%s: P%d.%d should be empty (r %d, n %d)", when, pat + 1, copy, r, B.n);
    else CHECK(r == 1 && same_loop(model[pat][copy], &B) && same_meta(m, model_m[pat][copy]), "%s: P%d.%d differs (r %d)", when, pat + 1, copy, r);
}
static void check_all(const char *when) { for (int i = 0; i < PATTERNS; i++) for (int c = 0; c < 2; c++) check_pattern(i, c, when); }

int main(void)
{
    sim_setup();
    proj_init(&SIMF);
    looper_init(&B, sink, NULL);

    /* 1. round trips, every size, small write steps; and loading while the save is still being written */
    for (int t = 0; t < 300; t++) {
        random_loop(&A, t % 10 == 0 ? LOOP_MAX_EVENTS : 400);
        pat_meta_t m = random_meta(), got;
        int r = proj_pattern_save(0, PAT_WORK, &A, &m);
        if (r == 0) { proj_make_room(proj_pattern_need(&A)); r = proj_pattern_save(0, PAT_WORK, &A, &m); }
        CHECK(r == 1, "round trip %d: save refused", t);
        if (proj_busy()) {                            /* mid-save: the load reads the RAM copy */
            proj_poll(10);
            int lr = proj_pattern_load(0, PAT_WORK, &B, &got);
            CHECK(lr == 1 && same_loop(&A, &B) && same_meta(got, m), "round trip %d: load during the save", t);
        }
        while (proj_busy()) CHECK(proj_poll(1 + (int)(rnd() % 50)) >= 0, "round trip %d: save failed", t);
        int lr = proj_pattern_load(0, PAT_WORK, &B, &got);
        if (visible(&A)) CHECK(lr == 1 && same_loop(&A, &B) && same_meta(got, m), "round trip %d: %d events back as %d (r %d)", t, visible(&A), B.n, lr);
        else CHECK(lr == 0 && B.n == 0, "round trip %d: empty save should read empty", t);
        if (visible(&A)) {
            uint8_t ml = 0; for (int i = 0; i < A.n; i++) if (looper_ev_visible(&A.ev[i]) && A.ev[i].layer > ml) ml = A.ev[i].layer;
            CHECK(B.layer == ml, "round trip %d: next pass %d, want %d", t, B.layer, ml);
        }
    }
    proj_pattern_save(0, PAT_WORK, &(looper_t){ 0 }, &(pat_meta_t){ 0 });   /* empty: deletes */
    CHECK(!proj_pattern_has(0, PAT_WORK), "an empty save deletes the copy");

    /* 2. the 16 patterns saved again and again, with power cuts during saves and cleanups */
    long cuts = 0, saves = 0;
    for (int t = 0; t < 4000; t++) {
        static int pat, copy; static looper_t *old; static pat_meta_t m;
        pat = (int)(rnd() % PATTERNS); copy = (int)(rnd() % 2);
        random_loop(&A, rnd() % 4 == 0 ? 1200 : 150);
        if (rnd() % 8 == 0) A.n = A.hidden = 0;       /* empty: delete */
        m = random_meta();
        old = model[pat][copy];
        sim_budget = rnd() % 3 == 0 ? (long)(rnd() % 2000) : -1;
        if (setjmp(sim_cut)) {                        /* power off and on */
            sim_budget = -1; cuts++;
            proj_init(&SIMF);
            pat_meta_t gm; memset(&gm, 0, sizeof gm); int r = proj_pattern_load((uint8_t)pat, (uint8_t)copy, &B, &gm);
            bool is_old = old ? (r == 1 && same_loop(old, &B) && same_meta(gm, model_m[pat][copy])) : r == 0;
            bool is_new = visible(&A) ? (r == 1 && same_loop(&A, &B) && same_meta(gm, m)) : r == 0;
            CHECK(is_old || is_new, "cut: pattern P%d.%d is neither old nor new (r %d)", pat + 1, copy, r);
            if (is_new && !is_old) model_set(pat, copy, &A, m);
            check_all("after a cut");
            continue;
        }
        bool ok = save_all((uint8_t)pat, (uint8_t)copy, &A, &m);
        sim_budget = -1;
        CHECK(ok, "save P%d.%d refused at %u of %u bytes", pat + 1, copy, (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
        if (ok) { model_set(pat, copy, &A, m); saves++; }
        if (t % 250 == 0) check_all("running");
    }
    check_all("end of part 2");
    proj_init(&SIMF); check_all("restarted");

    /* 3. dropping a working copy leaves the saved one; the masks follow */
    int full = -1; for (int i = 0; i < PATTERNS; i++) if (model[i][PAT_WORK]) { full = i; break; }
    CHECK(full >= 0 && proj_pattern_drop((uint8_t)full, PAT_WORK) && !proj_pattern_has((uint8_t)full, PAT_WORK), "drop a working copy");
    if (full >= 0) { model_set(full, PAT_WORK, &(looper_t){ 0 }, (pat_meta_t){ 0 }); check_all("after a drop"); }
    uint16_t mask = 0, unsaved = 0;
    for (int i = 0; i < PATTERNS; i++) { if (model[i][0] || model[i][1]) mask |= (uint16_t)(1u << i); if (model[i][1]) unsaved |= (uint16_t)(1u << i); }
    CHECK(proj_pattern_mask() == mask, "the mask of stored patterns (%04x, want %04x)", proj_pattern_mask(), mask);
    CHECK(proj_unsaved_mask() == unsaved, "the mask of unsaved patterns (%04x, want %04x)", proj_unsaved_mask(), unsaved);

    /* 3b. a pattern's settings: what it lacks comes back at its default; the setup's fields are not the pattern's */
    settings_defaults();
    S.fx_echo = 5; S.root = 3; S.track_ch[2] = 11;
    pat_meta_t pm; proj_meta_take(&pm, 0x00F0);
    S.fx_echo = 1; S.root = 7; S.fx_strum = 40; S.track_ch[2] = 4;
    proj_meta_apply(&pm);
    CHECK(S.fx_echo == 5 && S.root == 3 && S.fx_strum == 0 && S.track_ch[2] == 4, "pattern settings apply, the rest stays");
    pat_meta_t none; memset(&none, 0, sizeof none);
    S.fx_echo = 6; S.loop_len = 5; S.bpm = 150;
    proj_meta_apply(&none);
    CHECK(S.fx_echo == 0 && S.loop_len == 2 && S.bpm == 120 && S.track_ch[2] == 4, "no settings: the pattern's defaults");

    /* 4. settings: the setup is shared, the device settings are their own, the pattern's (tempo, effects) stay the pattern's */
    settings_defaults();
    S.track_ch[3] = 9; S.arp_rate = 6; S.gen[2].density = 77;               /* setup */
    S.keymap = 1; S.vel_curve = 2; S.clk_out_ppqn = 3;                        /* device */
    S.root = 5; S.loop_len = 4; S.bpm = 97; S.fx_echo = 3;                    /* pattern */
    CHECK(proj_save_setup(7), "save the setup");
    CHECK(proj_save_global(), "save the device settings");
    uint32_t sc = proj_setup_crc(7), gc = proj_global_crc();
    S.track_ch[3] = 3; S.arp_rate = 1; S.gen[2].density = 10; S.fx_echo = 0; S.keymap = 2; S.root = 9; S.loop_len = 1; S.bpm = 120;
    CHECK(proj_setup_crc(7) != sc, "a setup change shows");
    CHECK(proj_setup_crc(7) == proj_setup_crc(7), "the setup crc is stable");
    uint8_t pat = 0;
    CHECK(proj_load_setup(&pat) == 1, "load the setup");
    CHECK(S.track_ch[3] == 9 && S.arp_rate == 6 && S.gen[2].density == 77 && pat == 7, "the setup comes back");
    CHECK(S.keymap == 2 && S.root == 9 && S.loop_len == 1 && S.bpm == 120 && S.fx_echo == 0, "loading the setup keeps device and pattern settings");
    S.keymap = 1;
    CHECK(proj_setup_crc(7) == sc, "setup unchanged after load: same crc");
    S.keymap = 0; S.vel_curve = 0; S.clk_out_ppqn = 0;
    proj_init(&SIMF);
    CHECK(proj_load_global() && S.keymap == 1 && S.vel_curve == 2 && S.clk_out_ppqn == 3, "device settings back");
    CHECK(proj_global_crc() == gc, "device settings unchanged after load: same crc");

    /* 5. every setting has a numbered field: a byte set anywhere in S comes back through pack + unpack, except the
     *    struct's padding. A new setting without a field changes the count and fails here. */
    int uncovered = 0; char where[200] = "";
    for (size_t i = 0; i < sizeof(settings_t); i++) {
        static uint8_t b[1024];
        memset(&S, 0, sizeof S); ((uint8_t *)&S)[i] = 0xA5;
        int n = settings_pack(b, sizeof b, SK_GLOBAL | SK_SETUP | SK_PATTERN);
        memset(&S, 0, sizeof S);
        settings_unpack(b, n, SK_GLOBAL | SK_SETUP | SK_PATTERN);
        if (((uint8_t *)&S)[i] != 0xA5) { uncovered++; snprintf(where + strlen(where), sizeof where - strlen(where), " %zu", i); }
    }
    printf("settings: %zu bytes, %d not in a field (padding):%s\n", sizeof(settings_t), uncovered, where);
    CHECK(uncovered == SETTINGS_PADDING, "settings: %d bytes outside the numbered fields, expected %d", uncovered, SETTINGS_PADDING);

    printf("project: 300 round trips, %ld pattern saves, %ld power cuts, %lu erases, %u of %u bytes in use\n",
           saves, cuts, sim_erases, (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
    if (fails) { printf("project: %d FAILURES\n", fails); return 1; }
    printf("project: all checks passed\n");
    return 0;
}
