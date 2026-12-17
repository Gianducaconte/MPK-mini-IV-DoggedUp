/* MPK mini IV DoggedUp: backup of the set over USB MIDI. backup.h describes the messages. */
#include "backup.h"
#include "project.h"
#include "store.h"
#include <string.h>

#define PROTO 2
#define HEAD_FIXED 13     /* a pattern head as sent: format 2, length (2), next pass, events (2), CRC of the events (4),
                           * evolving tracks (2), settings bytes; then the pattern's settings (numbered fields) */
enum { C_INFO = 0x01, C_GLOBAL, C_SETUP, C_PAT_HEAD, C_PAT_DATA,
       C_BEGIN = 0x10, C_PUT_GLOBAL, C_PUT_SETUP, C_PUT_HEAD, C_PUT_DATA, C_PUT_END, C_END, C_PUT_EMPTY, C_ACK = 0x7F };

static void (*send_fn)(const uint8_t *m, int n);
static bool restoring;
static uint32_t last_ms;
static struct { bool open; uint8_t pat, copy; pat_info_t info; uint32_t got; } PUT;

void backup_init(void (*send)(const uint8_t *m, int n)) { send_fn = send; restoring = false; PUT.open = false; }
bool backup_restoring(void) { return restoring; }

/* ------------------------------------------------------------------ 7-bit packing: each 7 bytes become 8 (high bits first) */
static int pack7(const uint8_t *in, int n, uint8_t *out)
{
    int k = 0;
    for (int i = 0; i < n; i += 7) {
        int g = n - i < 7 ? n - i : 7, h = k++;
        out[h] = 0;
        for (int j = 0; j < g; j++) { out[h] |= (uint8_t)((in[i + j] >> 7) << j); out[k++] = in[i + j] & 0x7F; }
    }
    return k;
}
static int unpack7(const uint8_t *in, int n, uint8_t *out, int max)
{
    int k = 0;
    for (int i = 0; i < n; ) {
        uint8_t hi = in[i++];
        for (int j = 0; j < 7 && i < n; j++, i++) { if (k >= max) return -1; out[k++] = (uint8_t)(in[i] | ((hi >> j & 1) << 7)); }
    }
    return k;
}

static uint8_t cur_seq;
static void reply(uint8_t cmd, const uint8_t *data, int n)
{
    static uint8_t m[BACKUP_MAX_SYSEX];
    int k = 0;
    m[k++] = 0xF0; m[k++] = 0x7D; m[k++] = 0x44; m[k++] = 0x55; m[k++] = cmd; m[k++] = cur_seq;
    k += pack7(data, n, m + k);
    m[k++] = 0xF7;
    if (send_fn) send_fn(m, k);
}
static void ack(backup_status_t st) { uint8_t b = (uint8_t)st; reply(C_ACK, &b, 1); }

static void put16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *b, uint32_t v) { put16(b, v); put16(b + 2, v >> 16); }
static uint32_t get16(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t get32(const uint8_t *b) { return get16(b) | get16(b + 2) << 16; }

/* ------------------------------------------------------------------ requests */
static void on_message(uint8_t cmd, const uint8_t *d, int n)
{
    static uint8_t b[BACKUP_MAX_SYSEX];
    switch (cmd) {
    case C_INFO: {                                    /* protocol, firmware, memory, the pattern in use, what is stored */
        app_backup_flush();
        uint8_t tmp[1];
        b[0] = PROTO;
        memcpy(b + 1, app_version(), 5);
        put32(b + 6, store_capacity_bytes()); put32(b + 10, store_used_bytes());
        b[14] = app_current_pattern();
        put16(b + 15, proj_pattern_mask());
        b[17] = proj_record_get(REC_SETUP, tmp, 0) != 0;   /* -1 = there is one (it didn't fit in 0 bytes) */
        b[18] = proj_record_get(REC_GLOBAL, tmp, 0) != 0;
        put16(b + 19, proj_unsaved_mask());
        reply(C_INFO | 0x40, b, 21);
        return; }
    case C_GLOBAL: case C_SETUP: {
        int len = proj_record_get(cmd == C_GLOBAL ? REC_GLOBAL : REC_SETUP, b + 2, (int)sizeof b - 64);
        if (len < 0) { ack(BK_BAD_DATA); return; }
        put16(b, (uint32_t)len);
        reply(cmd | 0x40, b, 2 + len);
        return; }
    case C_PAT_HEAD: {                                /* pat, copy -> pat, copy, there, head bytes (2), head */
        if (n < 2 || d[0] >= PATTERNS || d[1] > PAT_WORK) { ack(BK_BAD_MESSAGE); return; }
        pat_info_t in;
        b[0] = d[0]; b[1] = d[1]; b[2] = proj_pattern_info(d[0], d[1], &in);
        int hl = 0;
        if (b[2]) {
            uint8_t *h = b + 5;
            h[0] = 2; put16(h + 1, in.length); h[3] = in.layer; put16(h + 4, in.nev); put32(h + 6, in.crc);
            put16(h + 10, in.m.evolve); h[12] = in.m.len; memcpy(h + HEAD_FIXED, in.m.s, in.m.len);
            hl = HEAD_FIXED + in.m.len;
        }
        put16(b + 3, (uint32_t)hl);
        reply(C_PAT_HEAD | 0x40, b, 5 + hl);
        return; }
    case C_PAT_DATA: {                                /* pat, copy, off (4), n -> pat, copy, off, n, bytes */
        if (n < 7 || d[0] >= PATTERNS || d[1] > PAT_WORK || d[6] > BACKUP_DATA_MAX) { ack(BK_BAD_MESSAGE); return; }
        uint32_t off = get32(d + 2);
        int got = proj_pattern_read(d[0], d[1], off, b + 7, d[6]);
        if (got < 0) { ack(BK_BAD_DATA); return; }
        b[0] = d[0]; b[1] = d[1]; put32(b + 2, off); b[6] = (uint8_t)got;
        reply(C_PAT_DATA | 0x40, b, 7 + got);
        return; }

    case C_BEGIN:
        if (!restoring) app_backup_begin();
        restoring = true; PUT.open = false;
        ack(BK_OK);
        return;
    case C_PUT_GLOBAL: case C_PUT_SETUP: {
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        if (n < 2 || (int)get16(d) != n - 2) { ack(BK_BAD_MESSAGE); return; }
        int r = proj_record_put(cmd == C_PUT_GLOBAL ? REC_GLOBAL : REC_SETUP, d + 2, n - 2);
        ack(r > 0 ? BK_OK : r == 0 ? BK_NO_ROOM : BK_BAD_DATA);
        return; }
    case C_PUT_EMPTY:                                 /* pat, copy */
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        if (n < 2 || d[0] >= PATTERNS || d[1] > PAT_WORK) { ack(BK_BAD_MESSAGE); return; }
        ack(proj_pattern_drop(d[0], d[1]) ? BK_OK : BK_NO_ROOM);
        return;
    case C_PUT_HEAD: {                                /* pat, copy, head bytes (2), head */
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        if (n < 4 || d[0] >= PATTERNS || d[1] > PAT_WORK) { ack(BK_BAD_MESSAGE); return; }
        int hl = (int)get16(d + 2);
        const uint8_t *h = d + 4;
        if (hl != n - 4 || hl < HEAD_FIXED || h[0] != 2 || h[12] > PAT_SETTINGS_MAX || hl != HEAD_FIXED + h[12]) { ack(BK_BAD_MESSAGE); return; }
        pat_info_t *in = &PUT.info;
        memset(in, 0, sizeof *in);
        in->length = (uint16_t)get16(h + 1); in->layer = h[3]; in->nev = (uint16_t)get16(h + 4); in->crc = get32(h + 6);
        in->m.evolve = (uint16_t)get16(h + 10); in->m.len = h[12]; memcpy(in->m.s, h + HEAD_FIXED, h[12]);
        in->bytes = (uint32_t)in->nev * 5u;
        if (!in->nev || in->bytes > proj_blob_size()) { PUT.open = false; ack(BK_BAD_DATA); return; }
        proj_blob();                                  /* free: a running save finishes first */
        PUT.open = true; PUT.pat = d[0]; PUT.copy = d[1]; PUT.got = 0;
        ack(BK_OK);
        return; }
    case C_PUT_DATA: {                                /* pat, copy, off (4), n, bytes */
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        if (n < 7 || !PUT.open || d[0] != PUT.pat || d[1] != PUT.copy || d[6] > BACKUP_DATA_MAX || n != 7 + d[6]) { ack(BK_BAD_MESSAGE); return; }
        uint32_t off = get32(d + 2);
        if (off != PUT.got || off + d[6] > PUT.info.bytes) { ack(BK_BAD_MESSAGE); return; }   /* in order, no gaps */
        memcpy(proj_blob() + off, d + 7, d[6]);
        PUT.got += d[6];
        ack(BK_OK);
        return; }
    case C_PUT_END: {                                 /* pat, copy: checked and written */
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        if (n < 2 || !PUT.open || d[0] != PUT.pat || d[1] != PUT.copy) { ack(BK_BAD_MESSAGE); return; }
        PUT.open = false;
        if (PUT.got != PUT.info.bytes) { ack(BK_BAD_DATA); return; }
        int r = proj_pattern_put(PUT.pat, PUT.copy, &PUT.info);
        ack(r > 0 ? BK_OK : r == 0 ? BK_NO_ROOM : BK_BAD_DATA);
        return; }
    case C_END:
        if (!restoring) { ack(BK_NOT_RESTORING); return; }
        restoring = false; PUT.open = false;
        app_backup_end(true);
        ack(BK_OK);
        return;
    default:
        ack(BK_BAD_MESSAGE);
    }
}

void backup_sysex(const uint8_t *m, int n, uint32_t now_ms)
{
    if (n < 7 || m[0] != 0xF0 || m[1] != 0x7D || m[2] != 0x44 || m[3] != 0x55 || m[n - 1] != 0xF7) return;
    static uint8_t d[BACKUP_MAX_SYSEX];
    cur_seq = m[5] & 0x7F;
    last_ms = now_ms;
    int k = unpack7(m + 6, n - 7, d, (int)sizeof d);
    if (k < 0) { ack(BK_BAD_MESSAGE); return; }
    on_message(m[4], d, k);
}

void backup_poll(uint32_t now_ms)
{
    if (restoring && now_ms - last_ms > 30000u) { restoring = false; PUT.open = false; app_backup_end(false); }
}
