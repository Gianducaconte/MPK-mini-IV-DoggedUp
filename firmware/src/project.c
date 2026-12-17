/* MPK mini IV DoggedUp: projects and patterns in the record store. project.h describes the records. */
#include "project.h"
#include "settings.h"
#include <string.h>

#define FMT      1
#define EV_BYTES 5                                    /* pos 13 bits, note 7, velocity 7, track 4, pass 8 */
#define ITEM(p)  ((uint8_t)((p) + 1))                 /* store item of pattern p */
_Static_assert(16 * LOOP_BAR <= 8192, "event positions must fit 13 bits");

typedef struct {
    uint8_t  fmt, nchunks;
    uint16_t nev;
    uint32_t bytes, crc;                              /* the packed events and their CRC */
    uint16_t length;
    uint8_t  layer, spare;
    pat_meta_t m;
} pat_hdr_t;

typedef struct { uint8_t fmt, pattern; uint16_t evolve, size; settings_t s; } proj_rec_t;
typedef struct { uint8_t fmt, project; uint16_t size; settings_t s; } glob_rec_t;

static uint8_t SAVEBUF[LOOP_MAX_EVENTS * EV_BYTES];  /* the loop being saved, packed */

static struct {
    bool busy;
    uint8_t proj, pat, chunk;
    uint32_t sid, done, clen;
    pat_hdr_t h;
    store_writer_t w;
} SV;

void proj_init(const store_flash_t *f) { memset(&SV, 0, sizeof SV); store_init(f); }

/* ------------------------------------------------------------------ packing */
static uint16_t visible_events(const looper_t *l)
{
    uint16_t n = 0;
    for (int i = 0; i < l->n; i++) if (looper_ev_visible(&l->ev[i])) n++;
    return n;
}
static uint32_t pack(const looper_t *l, uint8_t *out, uint8_t *maxlayer)
{
    uint32_t k = 0; uint8_t ml = 0;
    for (int i = 0; i < l->n; i++) {
        const loop_ev_t *e = &l->ev[i];
        if (!looper_ev_visible(e)) continue;
        uint64_t v = (uint64_t)(e->pos & 0x1FFFu) | (uint64_t)(e->note & 0x7Fu) << 13 | (uint64_t)(e->vel & 0x7Fu) << 20 |
                     (uint64_t)(e->ch & 0x0Fu) << 27 | (uint64_t)e->layer << 31;
        for (int b = 0; b < EV_BYTES; b++) out[k++] = (uint8_t)(v >> (8 * b));
        if (e->layer > ml) ml = e->layer;
    }
    if (maxlayer) *maxlayer = ml;
    return k;
}
static loop_ev_t unpack(const uint8_t *b)
{
    uint64_t v = 0;
    for (int i = 0; i < EV_BYTES; i++) v |= (uint64_t)b[i] << (8 * i);
    loop_ev_t e = { (uint16_t)(v & 0x1FFFu), (uint8_t)((v >> 13) & 0x7Fu), (uint8_t)((v >> 20) & 0x7Fu),
                    (uint8_t)((v >> 27) & 0x0Fu), (uint8_t)(v >> 31) };
    return e;
}

static uint32_t need_for(uint32_t bytes) { return bytes + STORE_REC_OVERHEAD * (bytes / 900u + 4u) + 256u; }
uint32_t proj_pattern_need(const looper_t *l) { return need_for((uint32_t)visible_events(l) * EV_BYTES); }

/* ------------------------------------------------------------------ pattern save: chunks a few words at a time, then the header */
bool proj_busy(void) { return SV.busy; }

static int fail(void) { store_end_save(); SV.busy = false; SV.w.active = false; return -1; }

int proj_poll(int max_words)
{
    if (!SV.busy) return 0;
    if (!SV.w.active) {
        if (SV.done == SV.h.bytes) {                  /* every chunk is in: the header makes it the pattern */
            SV.h.nchunks = SV.chunk;
            bool ok = store_put(REC_PAT_HDR, SV.proj, ITEM(SV.pat), 0, SV.sid, &SV.h, sizeof SV.h);
            store_end_save(); SV.busy = false;
            return ok ? 1 : -1;
        }
        uint32_t len = SV.h.bytes - SV.done, room = store_room();
        if (len > STORE_CHUNK_MAX) len = STORE_CHUNK_MAX;
        if (room >= 64 && len > room) len = room;     /* fill this sector before moving on */
        if (SV.chunk == 255 ||
            !store_begin(&SV.w, REC_PAT_CHUNK, SV.proj, ITEM(SV.pat), SV.chunk, SV.sid, SAVEBUF + SV.done, (uint16_t)len))
            return fail();
        SV.clen = len;
    }
    int r = store_feed(&SV.w, SAVEBUF + SV.done, max_words);
    if (r < 0) return fail();
    if (r == 1) { SV.done += SV.clen; SV.chunk++; }
    return 0;
}

bool proj_finish(void)
{
    while (SV.busy) if (proj_poll(1 << 20) < 0) return false;
    return true;
}

int proj_pattern_save(uint8_t proj, uint8_t pat, const looper_t *l, const pat_meta_t *m)
{
    if (proj < 1 || proj > PROJECTS || pat >= PATTERNS) return -1;
    if (SV.busy && !proj_finish()) { /* the earlier save failed: it keeps its old version, go on with this one */ }
    pat_hdr_t h;
    memset(&h, 0, sizeof h);
    h.fmt = FMT; h.length = l->length; h.m = *m;
    h.bytes = pack(l, SAVEBUF, &h.layer);
    h.nev = (uint16_t)(h.bytes / EV_BYTES);
    h.crc = store_crc32(SAVEBUF, h.bytes);
    if (!h.nev) {                                     /* empty: delete what is stored, if anything */
        if (!store_find(REC_PAT_HDR, proj, ITEM(pat), NULL, NULL)) return 1;
        if (store_free_bytes() < 64) return 0;
        return store_put(REC_PAT_HDR, proj, ITEM(pat), 0, 0, NULL, 0) ? 1 : -1;
    }
    if (store_free_bytes() < need_for(h.bytes)) return 0;
    memset(&SV, 0, sizeof SV);
    SV.busy = true; SV.proj = proj; SV.pat = pat; SV.h = h;
    SV.sid = store_new_sid();
    return 1;
}

/* ------------------------------------------------------------------ pattern load */
int proj_pattern_load(uint8_t proj, uint8_t pat, looper_t *l, pat_meta_t *m)
{
    pat_hdr_t h;
    uint32_t sid = 0;
    bool from_buf = SV.busy && SV.proj == proj && SV.pat == pat;   /* still being written: read the copy in RAM */
    if (from_buf) h = SV.h;
    else {
        uint16_t len;
        const uint8_t *p = store_find(REC_PAT_HDR, proj, ITEM(pat), &len, &sid);
        if (!p) { looper_clear(l); return 0; }
        if (len != sizeof h) { looper_clear(l); return -1; }
        memcpy(&h, p, sizeof h);
    }
    looper_clear(l);
    if (h.fmt != FMT || h.nev > LOOP_MAX_EVENTS || h.bytes != (uint32_t)h.nev * EV_BYTES) return -1;
    uint8_t carry[EV_BYTES]; int nc = 0;
    uint32_t got = 0, crc = 0xFFFFFFFFu;
    uint8_t maxl = 0;
    int parts = from_buf ? 1 : h.nchunks;            /* RAM copy: one part, all of it */
    for (int c = 0; c < parts; c++) {
        const uint8_t *p = SAVEBUF; uint16_t len = 0;
        if (!from_buf && !(p = store_find_chunk(proj, ITEM(pat), sid, (uint8_t)c, &len))) { looper_clear(l); return -1; }
        uint32_t n = from_buf ? h.bytes : len;
        if (got + n > h.bytes) { looper_clear(l); return -1; }
        crc = store_crc32_update(crc, p, n);
        for (uint32_t i = 0; i < n; i++) {           /* events may straddle chunks */
            carry[nc++] = p[i];
            if (nc < EV_BYTES) continue;
            nc = 0;
            loop_ev_t e = unpack(carry);
            l->ev[l->n++] = e;
            if (e.layer > maxl) maxl = e.layer;
        }
        got += n;
    }
    if (got != h.bytes || ~crc != h.crc) { looper_clear(l); return -1; }
    l->layer = maxl ? maxl : 1;                       /* the next recording pass comes after the loaded ones */
    l->edits++;
    *m = h.m;
    return 1;
}

bool proj_pattern_exists(uint8_t proj, uint8_t pat)
{
    if (SV.busy && SV.proj == proj && SV.pat == pat) return SV.h.nev > 0;
    return store_find(REC_PAT_HDR, proj, ITEM(pat), NULL, NULL) != NULL;
}
uint16_t proj_pattern_mask(uint8_t proj)
{
    uint16_t m = 0;
    for (uint8_t p = 0; p < PATTERNS; p++) if (proj_pattern_exists(proj, p)) m |= (uint16_t)(1u << p);
    return m;
}

bool proj_copy_patterns(uint8_t from, uint8_t to)
{
    if (from == to || !proj_finish()) return from == to;
    for (uint8_t pat = 0; pat < PATTERNS; pat++) {
        uint16_t len; uint32_t osid;
        const uint8_t *hp = store_find(REC_PAT_HDR, from, ITEM(pat), &len, &osid);
        if (!hp) {                                    /* nothing there: empty it in the copy too */
            if (store_find(REC_PAT_HDR, to, ITEM(pat), NULL, NULL) && !store_put(REC_PAT_HDR, to, ITEM(pat), 0, 0, NULL, 0)) return false;
            continue;
        }
        pat_hdr_t h;
        if (len != sizeof h) return false;
        memcpy(&h, hp, sizeof h);
        uint32_t sid = store_new_sid();
        for (int c = 0; c < h.nchunks; c++) {
            uint16_t cl;
            const uint8_t *cp = store_find_chunk(from, ITEM(pat), osid, (uint8_t)c, &cl);
            if (!cp || !store_put(REC_PAT_CHUNK, to, ITEM(pat), (uint8_t)c, sid, cp, cl)) { store_end_save(); return false; }
        }
        bool ok = store_put(REC_PAT_HDR, to, ITEM(pat), 0, sid, &h, sizeof h);
        store_end_save();
        if (!ok) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ settings records */
static void project_image(proj_rec_t *r, uint8_t pattern, uint16_t evolve)
{
    static const settings_t Z;
    memset(r, 0, sizeof *r);
    r->fmt = FMT; r->pattern = pattern; r->evolve = evolve; r->size = sizeof(settings_t);
    r->s = S;
    settings_copy_globals(&r->s, &Z);                 /* not the project's: zero, so they don't make it look changed */
    settings_copy_pattern(&r->s, &Z);
}
static void global_image(glob_rec_t *r, uint8_t project)
{
    memset(r, 0, sizeof *r);
    r->fmt = FMT; r->project = project; r->size = sizeof(settings_t);
    settings_copy_globals(&r->s, &S);
}

bool proj_save_project(uint8_t proj, uint8_t pattern, uint16_t evolve)
{
    if (proj < 1 || proj > PROJECTS) return false;
    proj_rec_t r; project_image(&r, pattern, evolve);
    return store_put(REC_PROJECT, proj, 0, 0, 0, &r, sizeof r);
}
int proj_load_project(uint8_t proj, uint8_t *pattern, uint16_t *evolve)
{
    settings_t keep = S;
    uint16_t len;
    const uint8_t *p = proj >= 1 && proj <= PROJECTS ? store_find(REC_PROJECT, proj, 0, &len, NULL) : NULL;
    proj_rec_t r;
    if (p && len == sizeof r) memcpy(&r, p, sizeof r);
    if (!p || len != sizeof r || r.fmt != FMT || r.size != sizeof(settings_t)) {
        settings_defaults();                          /* a new project: its own settings start fresh */
        settings_copy_globals(&S, &keep);
        settings_copy_pattern(&S, &keep);
        *pattern = 0; *evolve = 0;
        return 0;
    }
    S = r.s;
    settings_copy_globals(&S, &keep);
    settings_copy_pattern(&S, &keep);                 /* the pattern brings its own when it loads */
    *pattern = (uint8_t)(r.pattern % PATTERNS); *evolve = r.evolve;
    return 1;
}
uint32_t proj_project_crc(uint8_t pattern, uint16_t evolve)
{
    proj_rec_t r; project_image(&r, pattern, evolve);
    return store_crc32(&r, sizeof r);
}

bool proj_save_global(uint8_t project)
{
    glob_rec_t r; global_image(&r, project);
    return store_put(REC_GLOBAL, 0, 0, 0, 0, &r, sizeof r);
}
bool proj_load_global(uint8_t *project)
{
    uint16_t len;
    const uint8_t *p = store_find(REC_GLOBAL, 0, 0, &len, NULL);
    glob_rec_t r;
    if (!p || len != sizeof r) return false;
    memcpy(&r, p, sizeof r);
    if (r.fmt != FMT || r.size != sizeof(settings_t)) return false;
    settings_copy_globals(&S, &r.s);
    if (r.project >= 1 && r.project <= PROJECTS) *project = r.project;
    return true;
}
uint32_t proj_global_crc(uint8_t project)
{
    glob_rec_t r; global_image(&r, project);
    return store_crc32(&r, sizeof r);
}

bool proj_make_room(uint32_t need)
{
    if (SV.busy) return store_free_bytes() >= need;   /* never clean up under a running save */
    for (int i = 0; i < 2 * STORE_MAX_SECTORS && store_free_bytes() < need; i++)
        if (!store_gc_useful() || !store_gc_step()) break;
    return store_free_bytes() >= need;
}
