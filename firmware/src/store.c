/* MPK mini IV DoggedUp: record store in flash. store.h explains the layout and the power-cut rules.
 *
 * Ring order: records are appended at the head and the head only moves on into an erased sector, so going round the
 * ring from the head, the written sectors come oldest first. Cleanup always takes that oldest one (the tail), copies
 * what is still current to the head (new sequence numbers, same save ids) and erases it. A deleted key's 0-byte record
 * is dropped when it reaches the tail: every older record of that key was in an older sector, already gone, or is in
 * the same one. */
#include "store.h"
#include <string.h>

#define MAGIC    0x32475544u                          /* "DUG2": the record is complete */
#define ERASED   0xFFFFFFFFu
#define W        STORE_SECTOR_WORDS
#define RESERVE  3                                    /* erased sectors kept back so a cleanup can always copy, even
                                                       * one started again after a power cut stopped it half-way */

static const store_flash_t *F;
static uint16_t idx[STORE_PROJECTS][STORE_ITEMS];    /* virtual word address + 1 of the newest record, 0 = none */
static uint16_t free_off[STORE_MAX_SECTORS];         /* first free word in each sector; W = full */
static uint32_t sec_seq[STORE_MAX_SECTORS];          /* highest sequence number in each sector (0 = none) */
static uint32_t next_seq = 1, pending_sid;
static int head;                                      /* the sector being appended to */
static bool used_dirty = true;
static uint32_t used_cache;

/* ------------------------------------------------------------------ CRC-32 (IEEE), nibble table */
static uint32_t CRC16T[16];
uint32_t store_crc32_update(uint32_t c, const void *data, uint32_t len)
{
    if (!CRC16T[1]) for (uint32_t i = 0; i < 16; i++) {
        uint32_t x = i; for (int k = 0; k < 4; k++) x = (x >> 1) ^ (0xEDB88320u & (0u - (x & 1u))); CRC16T[i] = x;
    }
    const uint8_t *p = data;
    while (len--) { c ^= *p++; c = (c >> 4) ^ CRC16T[c & 15u]; c = (c >> 4) ^ CRC16T[c & 15u]; }
    return c;
}
uint32_t store_crc32(const void *data, uint32_t len) { return ~store_crc32_update(0xFFFFFFFFu, data, len); }

/* ------------------------------------------------------------------ access. vw = virtual word address: sector * W + word */
static uint32_t addr_of(uint32_t vw) { return F->addr[vw / W] + (vw % W) * 4u; }
static uint32_t rd(uint32_t vw) { return *F->map(addr_of(vw)); }
static const uint8_t *ptr(uint32_t vw) { return (const uint8_t *)F->map(addr_of(vw)); }
static uint32_t nwords(uint32_t len) { return STORE_HDR_WORDS + (len + 3u) / 4u; }
static uint32_t r_len(uint32_t vw)  { return rd(vw + 3) & 0xFFFFu; }
static uint8_t r_type(uint32_t vw)  { return (uint8_t)rd(vw + 1); }
static uint8_t r_proj(uint32_t vw)  { return (uint8_t)(rd(vw + 1) >> 8); }
static uint8_t r_item(uint32_t vw)  { return (uint8_t)(rd(vw + 1) >> 16); }
static uint8_t r_chunk(uint32_t vw) { return (uint8_t)(rd(vw + 1) >> 24); }
static uint32_t r_sid(uint32_t vw)  { return rd(vw + 4); }

static uint32_t rec_crc(const uint32_t h[4], const void *data, uint32_t len)   /* h = w1..w4 */
{
    return ~store_crc32_update(store_crc32_update(0xFFFFFFFFu, h, 16), data, len);
}
static bool valid(uint32_t vw)                        /* a complete record: marker and CRC */
{
    if (rd(vw) != MAGIC) return false;
    uint32_t len = r_len(vw);
    if (len > STORE_MAX_PAYLOAD) return false;
    uint32_t h[4] = { rd(vw + 1), rd(vw + 2), rd(vw + 3), rd(vw + 4) };
    return rec_crc(h, ptr(vw + STORE_HDR_WORDS), len) == rd(vw + 5);
}

static uint16_t *slot(uint8_t type, uint8_t proj, uint8_t item)
{
    if (proj >= STORE_PROJECTS || item >= STORE_ITEMS) return NULL;
    if (type == REC_GLOBAL) return proj == 0 && item == 0 ? &idx[0][0] : NULL;
    if (type == REC_SETUP) return proj && item == 0 ? &idx[proj][0] : NULL;
    if (type == REC_PAT_HDR) return proj && item ? &idx[proj][item] : NULL;
    return NULL;
}
static void index_record(uint32_t vw)                 /* a valid record: is it the newest of its key? */
{
    uint32_t seq = rd(vw + 2);
    if (seq >= next_seq) next_seq = seq + 1;
    uint16_t *s = slot(r_type(vw), r_proj(vw), r_item(vw));
    if (!s) return;
    if (!*s || rd(*s - 1u + 2) < seq) *s = (uint16_t)(vw + 1);
}

/* walk the records of sector s: fn(vw) for each complete one; returns the first free word (W = none) */
static uint16_t walk(int s, void (*fn)(uint32_t vw))
{
    uint32_t base = (uint32_t)s * W, off = 0;
    while (off + STORE_HDR_WORDS <= W) {
        uint32_t vw = base + off;
        bool blank = true;
        for (uint32_t i = 0; i < STORE_HDR_WORDS && blank; i++) blank = rd(vw + i) == ERASED;
        if (blank) return (uint16_t)off;              /* free from here */
        uint32_t w3 = rd(vw + 3), len = w3 & 0xFFFFu;
        if (w3 == ERASED || len > STORE_MAX_PAYLOAD || off + nwords(len) > W) return W;   /* can't step over it */
        if (fn && valid(vw)) fn(vw);
        off += nwords(len);
    }
    return W;
}
static int walk_sector;
static void note_seq(uint32_t vw) { uint32_t q = rd(vw + 2); if (q > sec_seq[walk_sector]) sec_seq[walk_sector] = q; index_record(vw); }

void store_init(const store_flash_t *f)
{
    F = f;
    memset(idx, 0, sizeof idx);
    next_seq = 1; head = 0; pending_sid = 0; used_dirty = true;
    for (int s = 0; s < F->n; s++) {
        walk_sector = s; sec_seq[s] = 0; free_off[s] = walk(s, note_seq);
        for (uint32_t i = free_off[s]; i < W; i++)    /* the free part must be really erased (a cut erase isn't) */
            if (rd((uint32_t)s * W + i) != ERASED) { free_off[s] = W; break; }
    }
    uint32_t best = 0;                                /* append after the newest data */
    for (int s = 0; s < F->n; s++) if (sec_seq[s] > best) { best = sec_seq[s]; head = s; }
}

/* ------------------------------------------------------------------ reading */
const uint8_t *store_find(uint8_t type, uint8_t proj, uint8_t item, uint16_t *len, uint32_t *sid)
{
    uint16_t *s = slot(type, proj, item);
    if (!s || !*s) return NULL;
    uint32_t vw = *s - 1u;
    if (!r_len(vw)) return NULL;                      /* deleted */
    if (len) *len = (uint16_t)r_len(vw);
    if (sid) *sid = r_sid(vw);
    return ptr(vw + STORE_HDR_WORDS);
}

static uint32_t chunk_vw(uint8_t proj, uint8_t item, uint32_t sid, uint8_t chunk)   /* newest copy, + 1; 0 = none */
{
    uint32_t best = 0, best_seq = 0;
    for (int s = 0; s < F->n; s++) {
        uint32_t base = (uint32_t)s * W;
        for (uint32_t off = 0; off < free_off[s] && off + STORE_HDR_WORDS <= W; ) {
            uint32_t vw = base + off, w3 = rd(vw + 3), l = w3 & 0xFFFFu;
            if (w3 == ERASED || l > STORE_MAX_PAYLOAD) break;
            if (r_type(vw) == REC_PAT_CHUNK && r_proj(vw) == proj && r_item(vw) == item && r_chunk(vw) == chunk &&
                r_sid(vw) == sid && rd(vw + 2) > best_seq && valid(vw)) { best = vw + 1; best_seq = rd(vw + 2); }
            off += nwords(l);
        }
    }
    return best;
}
const uint8_t *store_find_chunk(uint8_t proj, uint8_t item, uint32_t sid, uint8_t chunk, uint16_t *len)
{
    uint32_t v = chunk_vw(proj, item, sid, chunk);
    if (!v) return NULL;
    if (len) *len = (uint16_t)r_len(v - 1);
    return ptr(v - 1 + STORE_HDR_WORDS);
}

uint32_t store_new_sid(void) { pending_sid = next_seq++; return pending_sid; }
void store_end_save(void) { pending_sid = 0; }

/* ------------------------------------------------------------------ space */
/* erased sectors the head can move into: the run right after it. (An erased sector further round, behind a written one,
 * is reached only after cleanup has taken the written one: counting it would promise room a write can't get.) */
static int free_sectors(void)
{
    int n = 0;
    for (int i = 1; i < F->n && free_off[(head + i) % F->n] == 0; i++) n++;
    return n;
}

uint32_t store_room(void)
{
    uint32_t left = W - free_off[head];
    return left > STORE_HDR_WORDS ? (left - STORE_HDR_WORDS) * 4u : 0;
}
uint32_t store_free_bytes(void)
{
    int fs = free_sectors() - RESERVE;
    if (fs < 0) return 0;                             /* a cut cleanup used some of the reserve: cleanup refills it first */
    return (W - free_off[head]) * 4u + (fs > 0 ? (uint32_t)fs * STORE_SECTOR_BYTES : 0);
}

/* room for nw words at the head, moving on to the next erased sector if needed */
static bool reserve(uint32_t nw, bool may_use_reserve, uint32_t *out)
{
    /* Writing on while the reserve is short would let one power cut after another use it up, and then no cleanup could
     * ever run again. A deletion may still go in: it is what makes room. */
    if (!may_use_reserve && nw > STORE_HDR_WORDS && free_sectors() < RESERVE) return false;
    for (int tries = 0; tries < 2; tries++) {
        if (free_off[head] + nw <= W) {
            uint32_t vw = (uint32_t)head * W + free_off[head];
            bool clean = true;
            for (uint32_t i = 0; i < nw && clean; i++) clean = rd(vw + i) == ERASED;
            if (clean) { *out = vw; return true; }
        }
        int nx = (head + 1) % F->n;                   /* the ring moves on only into an erased sector */
        if (nx == head || free_off[nx] != 0) return false;
        if (!may_use_reserve && free_sectors() <= RESERVE) return false;
        free_off[head] = W;                           /* whatever is left here stays unused */
        head = nx;
    }
    return false;
}

static bool prog(uint32_t vw, uint32_t word)
{
    bool ok = F->program(addr_of(vw), word) && rd(vw) == word;
    if (!ok) free_off[vw / W] = W;                    /* never append after a failed word */
    return ok;
}

/* ------------------------------------------------------------------ writing */
static bool begin(store_writer_t *w, uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid,
                  const void *data, uint16_t len, bool gc)
{
    w->active = false;
    if (len > STORE_MAX_PAYLOAD) return false;
    uint32_t vw, nw = nwords(len);
    if (!reserve(nw, gc, &vw)) return false;
    uint32_t seq = next_seq++;
    free_off[head] = (uint16_t)(vw % W + nw);         /* claimed, even if the write fails */
    if (seq > sec_seq[head]) sec_seq[head] = seq;
    uint32_t h[4] = { (uint32_t)type | (uint32_t)proj << 8 | (uint32_t)item << 16 | (uint32_t)chunk << 24, seq, len, sid };
    w->base = vw; w->len = len; w->done = 0; w->crc = rec_crc(h, data, len);
    if (!prog(vw + 3, h[2]) || !prog(vw + 1, h[0]) || !prog(vw + 2, h[1]) || !prog(vw + 4, h[3]) || !prog(vw + 5, w->crc))
        return false;
    w->active = true;
    used_dirty = true;
    return true;
}
bool store_begin(store_writer_t *w, uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid,
                 const void *data, uint16_t len)
{
    return begin(w, type, proj, item, chunk, sid, data, len, false);
}

int store_feed(store_writer_t *w, const void *data, int max_words)
{
    if (!w->active) return -1;
    const uint8_t *p = data;
    while (w->done < w->len && max_words-- > 0) {
        uint32_t word = 0;
        for (uint32_t b = 0; b < 4; b++)             /* bytes past the end stay 0xFF */
            word |= (uint32_t)(w->done + b < w->len ? p[w->done + b] : 0xFFu) << (8 * b);
        if (!prog(w->base + STORE_HDR_WORDS + w->done / 4, word)) { w->active = false; return -1; }
        w->done += 4;
        if (w->done > w->len) w->done = w->len;
    }
    if (w->done < w->len) return 0;
    w->active = false;
    uint32_t h[4] = { rd(w->base + 1), rd(w->base + 2), rd(w->base + 3), rd(w->base + 4) };
    if (rec_crc(h, ptr(w->base + STORE_HDR_WORDS), w->len) != w->crc) return -1;   /* source changed, or a bad word */
    if (!prog(w->base, MAGIC)) return -1;             /* the commit */
    index_record(w->base);
    used_dirty = true;
    return 1;
}

static bool put(uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid, const void *data, uint16_t len, bool gc)
{
    store_writer_t w;
    if (!begin(&w, type, proj, item, chunk, sid, data, len, gc)) return false;
    return store_feed(&w, data, 1 << 20) == 1;
}
bool store_put(uint8_t type, uint8_t proj, uint8_t item, uint8_t chunk, uint32_t sid, const void *data, uint16_t len)
{
    return put(type, proj, item, chunk, sid, data, len, false);
}

/* ------------------------------------------------------------------ cleanup */
/* still current? the newest record of its key (not a deletion), or the newest copy of a chunk of the current pattern
 * save (or of the save being written) */
static bool live(uint32_t vw)
{
    uint8_t t = r_type(vw);
    if (t == REC_PAT_CHUNK) {
        uint32_t sid = r_sid(vw);
        bool cur = pending_sid && sid == pending_sid;
        if (!cur) {
            uint16_t *s = slot(REC_PAT_HDR, r_proj(vw), r_item(vw));
            cur = s && *s && r_len(*s - 1u) && r_sid(*s - 1u) == sid;
        }
        return cur && chunk_vw(r_proj(vw), r_item(vw), sid, r_chunk(vw)) == vw + 1;
    }
    uint16_t *s = slot(t, r_proj(vw), r_item(vw));
    return s && *s == vw + 1 && r_len(vw) > 0;
}

static bool gc_ok;
static void gc_copy(uint32_t vw)
{
    if (!gc_ok || !live(vw)) return;
    gc_ok = put(r_type(vw), r_proj(vw), r_item(vw), r_chunk(vw), r_sid(vw), ptr(vw + STORE_HDR_WORDS), (uint16_t)r_len(vw), true);
}

bool store_gc_step(void)
{
    int tail = -1;                                    /* the oldest written sector: first one after the head */
    for (int i = 1; i < F->n; i++) { int s = (head + i) % F->n; if (free_off[s] != 0) { tail = s; break; } }
    if (tail < 0) return false;
    gc_ok = true;
    walk(tail, gc_copy);                              /* copy what is still current to the head */
    if (!gc_ok) return false;                         /* no room to copy: keep the sector as it is */
    used_dirty = true;
    bool ok = F->erase(F->addr[tail]);
    for (uint32_t i = 0; i < W && ok; i++) ok = rd((uint32_t)tail * W + i) == ERASED;
    if (!ok) { free_off[tail] = W; return false; }
    for (int p = 0; p < STORE_PROJECTS; p++)          /* keys whose newest record was a dropped deletion */
        for (int i = 0; i < STORE_ITEMS; i++) if (idx[p][i] && (idx[p][i] - 1u) / W == (uint32_t)tail) idx[p][i] = 0;
    free_off[tail] = 0; sec_seq[tail] = 0;
    return true;
}

/* ------------------------------------------------------------------ accounting */
static uint32_t *usage_out, used_sum;
static void count_live(uint32_t vw)
{
    if (!live(vw)) return;
    uint32_t b = 4u * nwords(r_len(vw));
    used_sum += b;
    if (usage_out && r_proj(vw) < STORE_PROJECTS) usage_out[r_proj(vw)] += b;
}
void store_usage(uint32_t per_project[STORE_PROJECTS])
{
    if (per_project) memset(per_project, 0, sizeof(uint32_t) * STORE_PROJECTS);
    usage_out = per_project; used_sum = 0;
    for (int s = 0; s < F->n; s++) walk(s, count_live);
    usage_out = NULL;
    used_cache = used_sum; used_dirty = false;
}
uint32_t store_used_bytes(void) { if (used_dirty) store_usage(NULL); return used_cache; }
uint32_t store_capacity_bytes(void) { return (uint32_t)(F->n - RESERVE - 1) * STORE_SECTOR_BYTES; }

bool store_gc_useful(void)
{
    uint32_t written = 0;
    for (int s = 0; s < F->n; s++)
        if (s == head) written += free_off[s] * 4u;
        else if (free_off[s]) written += STORE_SECTOR_BYTES;
    uint32_t used = store_used_bytes();
    return written > used && written - used >= STORE_SECTOR_BYTES;
}
