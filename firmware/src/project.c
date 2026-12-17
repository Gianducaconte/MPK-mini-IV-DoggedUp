/* MPK mini IV DoggedUp: the set of 16 patterns in the record store. project.h describes the records. */
#include "project.h"
#include "settings.h"
#include <string.h>

#define FMT      2                                    /* pattern header: 2 = with its settings as numbered fields */
#define EV_BYTES 5                                    /* pos 13 bits, note 7, velocity 7, track 4, pass 8 */
#define ITEM(p, c) ((uint8_t)(1 + (p) + (c) * PATTERNS))   /* store item of pattern p's copy c */
_Static_assert(16 * LOOP_BAR <= 8192, "event positions must fit 13 bits");
_Static_assert(1 + 2 * PATTERNS <= STORE_ITEMS, "both copies of 16 patterns need store items");

typedef struct {
    uint8_t  fmt, nchunks;
    uint16_t nev;
    uint32_t bytes, crc;                              /* the packed events and their CRC */
    uint16_t length;
    uint8_t  layer, slen;                             /* slen: bytes of the pattern's settings that follow */
    uint16_t evolve;
} pat_hdr_t;                                          /* the header record: this, then the settings */
#define HDR_MAX (sizeof(pat_hdr_t) + PAT_SETTINGS_MAX)

#define REC_FMT  2                                    /* settings records: header bytes, then numbered fields */
#define REC_MAX  512

static uint8_t SAVEBUF[LOOP_MAX_EVENTS * EV_BYTES];  /* the loop being saved, packed */

static struct {
    bool busy;
    uint8_t pat, copy, chunk;
    uint32_t sid, done, clen;
    pat_hdr_t h;
    pat_meta_t m;
    store_writer_t w;
} SV;

void proj_init(const store_flash_t *f) { memset(&SV, 0, sizeof SV); store_init(f); }

/* ------------------------------------------------------------------ a pattern's own settings */
void proj_meta_take(pat_meta_t *m, uint16_t evolve)
{
    memset(m, 0, sizeof *m);
    m->evolve = evolve;
    int n = settings_pack(m->s, PAT_SETTINGS_MAX, SK_PATTERN);
    m->len = (uint8_t)(n > 0 ? n : 0);
}
void proj_meta_apply(const pat_meta_t *m)
{
    settings_t keep = S, def;
    settings_defaults(); def = S; S = keep;
    settings_copy_pattern(&S, &def);                  /* fields the record lacks: their defaults */
    if (!settings_unpack(m->s, m->len, SK_PATTERN)) settings_copy_pattern(&S, &def);
}
uint32_t proj_meta_crc(const pat_meta_t *m)
{
    return ~store_crc32_update(store_crc32_update(0xFFFFFFFFu, &m->evolve, 2), m->s, m->len);
}
static int header_bytes(uint8_t *b, const pat_hdr_t *h, const pat_meta_t *m)   /* the header record's payload */
{
    pat_hdr_t hh = *h; hh.slen = m->len; hh.evolve = m->evolve;
    memcpy(b, &hh, sizeof hh);
    memcpy(b + sizeof hh, m->s, m->len);
    return (int)sizeof hh + m->len;
}
static bool header_read(const uint8_t *p, uint16_t len, pat_hdr_t *h, pat_meta_t *m)
{
    if (len < sizeof *h) return false;
    memcpy(h, p, sizeof *h);
    if (h->fmt != FMT || h->slen > PAT_SETTINGS_MAX || len != sizeof *h + h->slen) return false;
    memset(m, 0, sizeof *m);
    m->evolve = h->evolve; m->len = h->slen;
    memcpy(m->s, p + sizeof *h, h->slen);
    return true;
}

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

static uint32_t need_for(uint32_t bytes) { return bytes + STORE_REC_OVERHEAD * (bytes / 900u + 4u) + 256u + HDR_MAX; }
uint32_t proj_pattern_need(const looper_t *l) { return need_for((uint32_t)visible_events(l) * EV_BYTES); }

/* ------------------------------------------------------------------ pattern save: chunks a few words at a time, then the header */
bool proj_busy(void) { return SV.busy; }

static int fail(void) { store_end_save(); SV.busy = false; SV.w.active = false; return -1; }

int proj_poll(int max_words)
{
    if (!SV.busy) return 0;
    if (!SV.w.active) {
        if (SV.done == SV.h.bytes) {                  /* every chunk is in: the header makes it the pattern */
            uint8_t hb[HDR_MAX];
            SV.h.nchunks = SV.chunk;
            int hl = header_bytes(hb, &SV.h, &SV.m);
            bool ok = store_put(REC_PAT_HDR, SET, ITEM(SV.pat, SV.copy), 0, SV.sid, hb, (uint16_t)hl);
            store_end_save(); SV.busy = false;
            return ok ? 1 : -1;
        }
        uint32_t len = SV.h.bytes - SV.done, room = store_room();
        if (len > STORE_CHUNK_MAX) len = STORE_CHUNK_MAX;
        if (room >= 64 && len > room) len = room;     /* fill this sector before moving on */
        if (SV.chunk == 255 ||
            !store_begin(&SV.w, REC_PAT_CHUNK, SET, ITEM(SV.pat, SV.copy), SV.chunk, SV.sid, SAVEBUF + SV.done, (uint16_t)len))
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

int proj_pattern_save(uint8_t pat, uint8_t copy, const looper_t *l, const pat_meta_t *m)
{
    if (pat >= PATTERNS || copy > PAT_WORK) return -1;
    if (SV.busy && !proj_finish()) { /* the earlier save failed: it keeps its old version, go on with this one */ }
    pat_hdr_t h;
    memset(&h, 0, sizeof h);
    h.fmt = FMT; h.length = l->length;
    h.bytes = pack(l, SAVEBUF, &h.layer);
    h.nev = (uint16_t)(h.bytes / EV_BYTES);
    h.crc = store_crc32(SAVEBUF, h.bytes);
    if (!h.nev) {                                     /* empty: delete what is stored, if anything */
        if (!store_find(REC_PAT_HDR, SET, ITEM(pat, copy), NULL, NULL)) return 1;
        if (store_free_bytes() < 64) return 0;
        return store_put(REC_PAT_HDR, SET, ITEM(pat, copy), 0, 0, NULL, 0) ? 1 : -1;
    }
    if (store_free_bytes() < need_for(h.bytes)) return 0;
    memset(&SV, 0, sizeof SV);
    SV.busy = true; SV.pat = pat; SV.copy = copy; SV.h = h; SV.m = *m;
    SV.sid = store_new_sid();
    return 1;
}

/* ------------------------------------------------------------------ pattern load */
int proj_pattern_load(uint8_t pat, uint8_t copy, looper_t *l, pat_meta_t *m)
{
    pat_hdr_t h;
    uint32_t sid = 0;
    bool from_buf = SV.busy && SV.pat == pat && SV.copy == copy;   /* still being written: read the copy in RAM */
    if (from_buf) { h = SV.h; *m = SV.m; }
    else {
        uint16_t len;
        const uint8_t *p = store_find(REC_PAT_HDR, SET, ITEM(pat, copy), &len, &sid);
        if (!p) { looper_clear(l); return 0; }
        if (!header_read(p, len, &h, m)) { looper_clear(l); return -1; }
    }
    looper_clear(l);
    if (h.nev > LOOP_MAX_EVENTS || h.bytes != (uint32_t)h.nev * EV_BYTES) return -1;
    uint8_t carry[EV_BYTES]; int nc = 0;
    uint32_t got = 0, crc = 0xFFFFFFFFu;
    uint8_t maxl = 0;
    int parts = from_buf ? 1 : h.nchunks;            /* RAM copy: one part, all of it */
    for (int c = 0; c < parts; c++) {
        const uint8_t *p = SAVEBUF; uint16_t len = 0;
        if (!from_buf && !(p = store_find_chunk(SET, ITEM(pat, copy), sid, (uint8_t)c, &len))) { looper_clear(l); return -1; }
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
    return 1;
}

bool proj_pattern_has(uint8_t pat, uint8_t copy)
{
    if (SV.busy && SV.pat == pat && SV.copy == copy) return SV.h.nev > 0;
    return store_find(REC_PAT_HDR, SET, ITEM(pat, copy), NULL, NULL) != NULL;
}
uint16_t proj_pattern_mask(void)
{
    uint16_t m = 0;
    for (uint8_t p = 0; p < PATTERNS; p++) if (proj_pattern_has(p, PAT_SAVED) || proj_pattern_has(p, PAT_WORK)) m |= (uint16_t)(1u << p);
    return m;
}
uint16_t proj_unsaved_mask(void)
{
    uint16_t m = 0;
    for (uint8_t p = 0; p < PATTERNS; p++) if (proj_pattern_has(p, PAT_WORK)) m |= (uint16_t)(1u << p);
    return m;
}
bool proj_pattern_drop(uint8_t pat, uint8_t copy)
{
    if (pat >= PATTERNS || copy > PAT_WORK || !proj_finish()) return false;
    if (!store_find(REC_PAT_HDR, SET, ITEM(pat, copy), NULL, NULL)) return true;
    return store_put(REC_PAT_HDR, SET, ITEM(pat, copy), 0, 0, NULL, 0) ||
           (proj_make_room(256) && store_put(REC_PAT_HDR, SET, ITEM(pat, copy), 0, 0, NULL, 0));
}

/* ------------------------------------------------------------------ settings records
 * setup:  REC_FMT, the pattern in use, then the fields the patterns share (settings.h)
 * global: REC_FMT, then the device-wide fields */
static int setup_image(uint8_t *b, uint8_t pattern)
{
    b[0] = REC_FMT; b[1] = pattern;
    int n = settings_pack(b + 2, REC_MAX - 2, SK_SETUP);
    return n < 0 ? -1 : n + 2;
}
static int global_image(uint8_t *b)
{
    b[0] = REC_FMT;
    int n = settings_pack(b + 1, REC_MAX - 1, SK_GLOBAL);
    return n < 0 ? -1 : n + 1;
}

bool proj_save_setup(uint8_t pattern)
{
    uint8_t b[REC_MAX]; int n = setup_image(b, pattern);
    return n > 0 && store_put(REC_SETUP, SET, 0, 0, 0, b, (uint16_t)n);
}
int proj_load_setup(uint8_t *pattern)
{
    settings_t keep = S;
    uint16_t len = 0;
    const uint8_t *p = store_find(REC_SETUP, SET, 0, &len, NULL);
    settings_defaults();                              /* fields the record lacks keep their defaults */
    settings_copy_globals(&S, &keep);
    settings_copy_pattern(&S, &keep);                 /* the pattern brings its own when it loads */
    *pattern = 0;
    if (!p || len < 2 || p[0] != REC_FMT) return 0;
    if (!settings_unpack(p + 2, len - 2, SK_SETUP)) {   /* malformed: the setup's defaults */
        settings_defaults(); settings_copy_globals(&S, &keep); settings_copy_pattern(&S, &keep);
        return 0;
    }
    *pattern = (uint8_t)(p[1] % PATTERNS);
    return 1;
}
uint32_t proj_setup_crc(uint8_t pattern)
{
    uint8_t b[REC_MAX]; int n = setup_image(b, pattern);
    return store_crc32(b, n > 0 ? (uint32_t)n : 0);
}

bool proj_save_global(void)
{
    uint8_t b[REC_MAX]; int n = global_image(b);
    return n > 0 && store_put(REC_GLOBAL, 0, 0, 0, 0, b, (uint16_t)n);
}
bool proj_load_global(void)
{
    uint16_t len = 0;
    const uint8_t *p = store_find(REC_GLOBAL, 0, 0, &len, NULL);
    if (!p || len < 1 || p[0] != REC_FMT) return false;
    settings_t keep = S;
    if (!settings_unpack(p + 1, len - 1, SK_GLOBAL)) { S = keep; return false; }
    return true;
}
uint32_t proj_global_crc(void)
{
    uint8_t b[REC_MAX]; int n = global_image(b);
    return store_crc32(b, n > 0 ? (uint32_t)n : 0);
}

/* ------------------------------------------------------------------ backup (backup.c): records and patterns as stored */
static bool record_ok(uint8_t type, const uint8_t *in, int len)   /* a settings record this firmware can read */
{
    int h = type == REC_SETUP ? 2 : 1;
    if (len < h || len > REC_MAX || in[0] != REC_FMT) return false;
    settings_t keep = S;                              /* check the fields parse, without keeping them */
    bool ok = settings_unpack(in + h, len - h, 0);
    S = keep;
    return ok;
}
int proj_record_get(uint8_t type, uint8_t *out, int max)
{
    uint16_t len;
    const uint8_t *p = (type == REC_GLOBAL || type == REC_SETUP) ? store_find(type, type == REC_GLOBAL ? 0 : SET, 0, &len, NULL) : NULL;
    if (!p) return 0;
    if (len > max) return -1;
    memcpy(out, p, len);
    return len;
}
int proj_record_put(uint8_t type, const uint8_t *in, int len)
{
    if (type != REC_GLOBAL && type != REC_SETUP) return -1;
    uint8_t p = type == REC_GLOBAL ? 0 : SET;
    if (!len) {                                       /* none in the backup: delete it here too */
        if (!store_find(type, p, 0, NULL, NULL) || store_put(type, p, 0, 0, 0, NULL, 0)) return 1;
        return proj_make_room(256) && store_put(type, p, 0, 0, 0, NULL, 0) ? 1 : 0;
    }
    if (!record_ok(type, in, len) || !proj_finish()) return -1;
    if (store_put(type, p, 0, 0, 0, in, (uint16_t)len)) return 1;
    return proj_make_room((uint32_t)len + 256u) && store_put(type, p, 0, 0, 0, in, (uint16_t)len) ? 1 : 0;
}

bool proj_pattern_info(uint8_t pat, uint8_t copy, pat_info_t *info)
{
    uint16_t len; pat_hdr_t h;
    const uint8_t *p = pat < PATTERNS && copy <= PAT_WORK ? store_find(REC_PAT_HDR, SET, ITEM(pat, copy), &len, NULL) : NULL;
    if (!p || !header_read(p, len, &h, &info->m)) return false;
    info->length = h.length; info->layer = h.layer; info->nev = h.nev; info->bytes = h.bytes; info->crc = h.crc;
    return true;
}
int proj_pattern_read(uint8_t pat, uint8_t copy, uint32_t off, uint8_t *out, int n)   /* bytes of the stored events */
{
    uint16_t len; uint32_t sid; pat_hdr_t h; pat_meta_t m;
    const uint8_t *p = pat < PATTERNS && copy <= PAT_WORK ? store_find(REC_PAT_HDR, SET, ITEM(pat, copy), &len, &sid) : NULL;
    if (!p || !header_read(p, len, &h, &m)) return -1;
    if (off >= h.bytes) return 0;
    if (n > (int)(h.bytes - off)) n = (int)(h.bytes - off);
    uint32_t at = 0; int got = 0;
    for (int c = 0; c < h.nchunks && got < n; c++) {
        uint16_t cl; const uint8_t *cp = store_find_chunk(SET, ITEM(pat, copy), sid, (uint8_t)c, &cl);
        if (!cp) return -1;
        for (uint32_t i = 0; i < cl && got < n; i++, at++) if (at >= off) out[got++] = cp[i];
    }
    return got;
}
uint8_t *proj_blob(void) { proj_finish(); return SAVEBUF; }
uint32_t proj_blob_size(void) { return sizeof SAVEBUF; }
int proj_pattern_put(uint8_t pat, uint8_t copy, const pat_info_t *info)   /* the events are in proj_blob() */
{
    if (pat >= PATTERNS || copy > PAT_WORK || SV.busy) return -1;
    if (info->nev > LOOP_MAX_EVENTS || info->bytes != (uint32_t)info->nev * EV_BYTES || !info->nev ||
        info->m.len > PAT_SETTINGS_MAX || store_crc32(SAVEBUF, info->bytes) != info->crc) return -1;
    settings_t keep = S;                              /* its settings must parse */
    bool ok = settings_unpack(info->m.s, info->m.len, 0);
    S = keep;
    if (!ok) return -1;
    pat_hdr_t h;
    memset(&h, 0, sizeof h);
    h.fmt = FMT; h.nev = info->nev; h.bytes = info->bytes; h.crc = info->crc; h.length = info->length; h.layer = info->layer;
    if (store_free_bytes() < need_for(h.bytes) && !proj_make_room(need_for(h.bytes))) return 0;
    memset(&SV, 0, sizeof SV);
    SV.busy = true; SV.pat = pat; SV.copy = copy; SV.h = h; SV.m = info->m;
    SV.sid = store_new_sid();
    return proj_finish() ? 1 : -1;
}

bool proj_make_room(uint32_t need)
{
    if (SV.busy) return store_free_bytes() >= need;   /* never clean up under a running save */
    for (int i = 0; i < 2 * STORE_MAX_SECTORS && store_free_bytes() < need; i++)
        if (!store_gc_useful() || !store_gc_step()) break;
    return store_free_bytes() >= need;
}
