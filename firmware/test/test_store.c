/* MPK mini IV DoggedUp: host test of the record store (src/store.c) on a simulated flash with power cuts.
 * Random writes of the global record, project records and chunked patterns (some deleted), cleanups in between,
 * and power cuts at random points of any program or erase. After every cut the store is started again from the
 * flash alone and every key must read back exactly as the model says; the key being written when the power went
 * may be either its old or its new value, nothing else. The memory count must match the model to the byte. */
#include "simflash.h"
#include <stdio.h>
#include <stdlib.h>

#define NPROJ 8
#define MAXREC 300
#define MAXPAT 12500
typedef struct { int len; uint8_t d[MAXREC]; } rec_t;        /* len 0 = none */
typedef struct { int len; uint8_t *d; } blob_t;              /* len 0 = empty */
typedef struct { uint8_t nchunks; uint32_t bytes, crc; } phdr_t;

static rec_t glob, proj[NPROJ + 1];
static blob_t pat[NPROJ + 1][17];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 20) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static uint32_t rnd_s = 99;
static uint32_t rnd(void) { rnd_s ^= rnd_s << 13; rnd_s ^= rnd_s >> 17; rnd_s ^= rnd_s << 5; return rnd_s; }

/* ---- reading back */
static int read_rec(uint8_t type, uint8_t p, rec_t *out)
{
    uint16_t len; const uint8_t *d = store_find(type, p, 0, &len, NULL);
    out->len = d ? len : 0;
    if (d) memcpy(out->d, d, len);
    return out->len;
}
static uint32_t pat_bytes;                           /* record bytes of the patterns read (for the memory check) */
static int read_pat(uint8_t p, uint8_t item, uint8_t *buf)   /* -1 = damaged */
{
    uint16_t len; uint32_t sid;
    const uint8_t *h = store_find(REC_PAT_HDR, p, item, &len, &sid);
    if (!h) return 0;
    if (len != sizeof(phdr_t)) return -1;
    phdr_t ph; memcpy(&ph, h, sizeof ph);
    pat_bytes += STORE_REC_OVERHEAD + ((len + 3u) & ~3u);
    uint32_t got = 0;
    for (int c = 0; c < ph.nchunks; c++) {
        uint16_t cl; const uint8_t *cp = store_find_chunk(p, item, sid, (uint8_t)c, &cl);
        if (!cp || got + cl > MAXPAT) return -1;
        memcpy(buf + got, cp, cl); got += cl;
        pat_bytes += STORE_REC_OVERHEAD + ((cl + 3u) & ~3u);
    }
    if (got != ph.bytes || store_crc32(buf, got) != ph.crc) return -1;
    return (int)got;
}
static bool same_rec(const rec_t *a, const rec_t *b) { return a->len == b->len && !memcmp(a->d, b->d, (size_t)a->len); }
static bool same_blob(const blob_t *a, const uint8_t *buf, int len) { return a->len == len && (!len || !memcmp(a->d, buf, (size_t)len)); }

static uint32_t model_bytes(void)
{
    uint32_t b = 0;
    if (glob.len) b += STORE_REC_OVERHEAD + ((glob.len + 3u) & ~3u);
    for (int p = 1; p <= NPROJ; p++) if (proj[p].len) b += STORE_REC_OVERHEAD + ((proj[p].len + 3u) & ~3u);
    return b;                                         /* patterns: counted while reading them back */
}
static void verify(const char *when)
{
    static uint8_t buf[MAXPAT]; rec_t r;
    read_rec(REC_GLOBAL, 0, &r); CHECK(same_rec(&r, &glob), "%s: global record", when);
    for (int p = 1; p <= NPROJ; p++) { read_rec(REC_SETUP, (uint8_t)p, &r); CHECK(same_rec(&r, &proj[p]), "%s: project %d", when, p); }
    pat_bytes = 0;
    for (int p = 1; p <= NPROJ; p++) for (int i = 1; i <= 16; i++) {
        int n = read_pat((uint8_t)p, (uint8_t)i, buf);
        CHECK(n >= 0 && same_blob(&pat[p][i], buf, n), "%s: pattern %d.%d (read %d, want %d)", when, p, i, n, pat[p][i].len);
    }
    CHECK(store_used_bytes() == model_bytes() + pat_bytes, "%s: memory count %u, model %u", when,
          (unsigned)store_used_bytes(), (unsigned)(model_bytes() + pat_bytes));
    CHECK(store_used_bytes() <= store_capacity_bytes(), "%s: over capacity", when);
}

/* ---- the operation in flight when the power goes: its key may end up old or new */
enum { OP_GLOBAL, OP_PROJECT, OP_PATTERN, OP_GC };
static int op, op_p, op_i;
static rec_t op_rec;
static blob_t op_blob;

static void resolve(void)                            /* after a cut: adopt what the flash holds, if it is old or new */
{
    static uint8_t buf[MAXPAT]; rec_t r;
    if (op == OP_GLOBAL || op == OP_PROJECT) {
        rec_t *m = op == OP_GLOBAL ? &glob : &proj[op_p];
        read_rec(op == OP_GLOBAL ? REC_GLOBAL : REC_SETUP, (uint8_t)(op == OP_GLOBAL ? 0 : op_p), &r);
        CHECK(same_rec(&r, m) || same_rec(&r, &op_rec), "cut: record %d is neither old nor new", op_p);
        *m = r;
    } else if (op == OP_PATTERN) {
        int n = read_pat((uint8_t)op_p, (uint8_t)op_i, buf);
        bool old = n >= 0 && same_blob(&pat[op_p][op_i], buf, n), nw = n >= 0 && same_blob(&op_blob, buf, n);
        CHECK(old || nw, "cut: pattern %d.%d is neither old nor new (read %d)", op_p, op_i, n);
        if (nw && !old) { free(pat[op_p][op_i].d); pat[op_p][op_i] = op_blob; op_blob.d = NULL; }
    }
}

static bool room_for(uint32_t need)                   /* clean up as the firmware would */
{
    for (int k = 0; k < 2 * SIM_SECTORS && store_free_bytes() < need; k++) if (!store_gc_useful() || !store_gc_step()) break;
    return store_free_bytes() >= need;
}

static bool write_pattern(void)                       /* chunks a few words at a time, sized to the room left, then header */
{
    uint32_t len = (uint32_t)op_blob.len;
    if (!len) return !store_find(REC_PAT_HDR, (uint8_t)op_p, (uint8_t)op_i, NULL, NULL) ||
                     store_put(REC_PAT_HDR, (uint8_t)op_p, (uint8_t)op_i, 0, 0, NULL, 0);
    uint32_t sid = store_new_sid(), done = 0; uint8_t c = 0;
    while (done < len) {
        uint32_t n = len - done, room = store_room();
        if (n > STORE_CHUNK_MAX) n = STORE_CHUNK_MAX;
        if (room >= 64 && n > room) n = room;
        store_writer_t w;
        if (!store_begin(&w, REC_PAT_CHUNK, (uint8_t)op_p, (uint8_t)op_i, c, sid, op_blob.d + done, (uint16_t)n)) { store_end_save(); return false; }
        int r;
        while ((r = store_feed(&w, op_blob.d + done, 1 + (int)(rnd() % 40))) == 0) { }
        if (r < 0) { store_end_save(); return false; }
        done += n; c++;
        /* a cleanup between chunks must keep them (the save is pending). The firmware never does this; the test does,
         * when there is room to spare, so the save itself still has the room it was promised */
        if (rnd() % 8 == 0 && store_free_bytes() > len - done + 3 * STORE_SECTOR_BYTES && store_gc_useful()) store_gc_step();
    }
    phdr_t h = { c, len, store_crc32(op_blob.d, len) };
    bool ok = store_put(REC_PAT_HDR, (uint8_t)op_p, (uint8_t)op_i, 0, sid, &h, sizeof h);
    store_end_save();
    return ok;
}

int main(int argc, char **argv)
{
    long iters = argc > 1 ? atol(argv[1]) : 20000;
    if (argc > 2) { rnd_s = (uint32_t)atol(argv[2]) * 2654435761u | 1u; sim_seed = rnd_s ^ 0x5bd1e995u; }
    sim_setup();
    store_init(&SIMF);
    static long done_ops, full, cut_resolved;     /* static: they survive the longjmp */
    for (long it = 0; it < iters; it++) {
        /* keep the model's data under ~70% of the capacity: big data means deletes */
        uint32_t load = store_used_bytes();
        bool shrink = load > store_capacity_bytes() * 7 / 10;
        uint32_t k = rnd() % 100;
        op = k < 10 ? OP_GLOBAL : k < 30 ? OP_PROJECT : k < 90 ? OP_PATTERN : OP_GC;
        op_p = 1 + (int)(rnd() % NPROJ); op_i = 1 + (int)(rnd() % 16);
        if (op == OP_GLOBAL || op == OP_PROJECT) {
            op_rec.len = (op == OP_PROJECT && (shrink || rnd() % 10 == 0)) ? 0 : 1 + (int)(rnd() % MAXREC);
            for (int i = 0; i < op_rec.len; i++) op_rec.d[i] = (uint8_t)rnd();
        }
        if (op == OP_PATTERN) {
            uint32_t r = rnd() % 100;
            op_blob.len = (shrink || r < 15) ? 0 : r < 75 ? 1 + (int)(rnd() % 2000) : 1 + (int)(rnd() % MAXPAT);
            op_blob.d = op_blob.len ? malloc((size_t)op_blob.len) : NULL;
            for (int i = 0; i < op_blob.len; i++) op_blob.d[i] = (uint8_t)rnd();
        }
        sim_budget = rnd() % 4 == 0 ? (long)(rnd() % 3000) : -1;   /* a quarter of the operations lose power somewhere */
        if (setjmp(sim_cut)) {                        /* power off, power on: the store knows only the flash */
            sim_budget = -1;
            store_init(&SIMF);
            resolve();
            verify("after a cut");
            cut_resolved++;
            free(op_blob.d); op_blob.d = NULL;
            continue;
        }
        bool ok = true;
        uint32_t need = op == OP_PATTERN ? (uint32_t)op_blob.len + STORE_REC_OVERHEAD * ((uint32_t)op_blob.len / 900u + 4u) + 256u
                                         : MAXREC + 64;
        if (op == OP_GLOBAL) { ok = room_for(MAXREC + 64) && store_put(REC_GLOBAL, 0, 0, 0, 0, op_rec.d, (uint16_t)op_rec.len); if (ok) glob = op_rec; }
        else if (op == OP_PROJECT) {
            ok = room_for(MAXREC + 64) && store_put(REC_SETUP, (uint8_t)op_p, 0, 0, 0, op_rec.d, (uint16_t)op_rec.len);
            if (ok) proj[op_p] = op_rec;
        } else if (op == OP_PATTERN) {
            ok = room_for(need) && write_pattern();
            if (ok) { free(pat[op_p][op_i].d); pat[op_p][op_i] = op_blob; op_blob.d = NULL; }
        } else if (store_gc_useful()) store_gc_step();
        sim_budget = -1;
        free(op_blob.d); op_blob.d = NULL;
        if (!ok) {
            full++;
            /* refusing is right only near the top: data + this write over 70% of the capacity */
            CHECK(store_used_bytes() + need > store_capacity_bytes() * 7 / 10, "stuck: refused %u bytes at %u of %u, free %u",
                  (unsigned)need, (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes(), (unsigned)store_free_bytes());
            /* and never for good: there is room, or cleanup can still make some */
            CHECK(store_free_bytes() > 0 || store_gc_step(), "locked: no room and no cleanup at %u of %u",
                  (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
        }
        done_ops++;
        if (it % 500 == 0) { verify("running"); store_init(&SIMF); verify("after a clean restart"); }
    }
    verify("end");
    store_init(&SIMF); verify("end, restarted");
    printf("store: %ld operations, %lu power cuts (%ld checked), %ld refused for room, %lu flash ops, %lu erases, "
           "%u of %u bytes in use\n", done_ops, sim_cuts, cut_resolved, full, sim_ops, sim_erases,
           (unsigned)store_used_bytes(), (unsigned)store_capacity_bytes());
    if (fails) { printf("store: %d FAILURES\n", fails); return 1; }
    printf("store: all checks passed\n");
    return 0;
}
