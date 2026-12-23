#!/usr/bin/env python3
"""Keep sets of 16 patterns on the computer: back up what an MPK mini IV running DoggedUp holds, and put a set back.
Every firmware update erases the keyboard's patterns, so: back up, flash, restore. A set is one file: the 16
patterns (notes, key, scale or style, bars, tempo, MIDI effects; the saved copy and, if there are unsaved changes, the
working copy), the setup they share (track channels, generator, arp) and the device settings (the menu).

  python3 tools/mpk_patterns.py backup                   # -> backup/set-YYYYMMDD-HHMMSS.json
  python3 tools/mpk_patterns.py list [FILE]              # what a set file holds (no FILE: what the keyboard holds)
  python3 tools/mpk_patterns.py restore FILE             # dry run: check the file, show what would be sent
  python3 tools/mpk_patterns.py restore FILE --write     # the keyboard's set becomes the file's
         [--only 3,7]  only these patterns (the others, the setup and the menu stay)
         [--no-global] keep the keyboard's menu settings    [--no-setup] keep the keyboard's setup

Settings travel as numbered fields, so a set saved on one firmware restores on a later one.
Messages (firmware/src/backup.h): F0 7D 44 55 <cmd> <seq> <data, 7-bit packed> F7. The computer asks, the keyboard
answers, one message at a time.
"""
import argparse, datetime, json, os, sys, time, zlib

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
SIG = bytes([0x7D, 0x44, 0x55])
C_INFO, C_GLOBAL, C_SETUP, C_PAT_HEAD, C_PAT_DATA = 0x01, 0x02, 0x03, 0x04, 0x05
C_BEGIN, C_PUT_GLOBAL, C_PUT_SETUP, C_PUT_HEAD, C_PUT_DATA, C_PUT_END, C_END, C_PUT_EMPTY = 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17
C_ACK = 0x7F
STATUS = {0: 'ok', 1: 'bad message', 2: 'memory full', 3: 'data damaged', 4: 'no restore running', 5: 'flash error'}
PROTO = 2
DATA_MAX = 192                     # pattern bytes per message (BACKUP_DATA_MAX)
HEAD_FIXED = 13                    # format 2, length, next pass, events, CRC, evolving tracks, settings bytes; then settings
COPIES = ('saved', 'work')         # each pattern's saved copy, and its working copy (unsaved changes)
FORMAT, VERSION = 'doggedup-set', 1
PORT = 'MPK mini IV DoggedUp'
REC_FMT = 2                        # settings records (firmware/src/project.c)
PATTERNS = 16


class Bad(Exception):
    pass


def rel(path): r = os.path.relpath(path); return os.path.abspath(path) if r.startswith('..') else r
def u16(b, o): return b[o] | b[o + 1] << 8
def u32(b, o): return u16(b, o) | u16(b, o + 2) << 16
def b16(v): return bytes([v & 0xFF, v >> 8 & 0xFF])
def b32(v): return b16(v & 0xFFFF) + b16(v >> 16)


def pack7(data):
    out = bytearray()
    for i in range(0, len(data), 7):
        g = data[i:i + 7]
        out.append(sum((b >> 7) << j for j, b in enumerate(g)))
        out += bytes(b & 0x7F for b in g)
    return bytes(out)


def unpack7(data):
    out, i = bytearray(), 0
    while i < len(data):
        hi = data[i]; i += 1
        for j in range(7):
            if i >= len(data): break
            out.append(data[i] | (hi >> j & 1) << 7); i += 1
    return bytes(out)


# ------------------------------------------------------------------ the keyboard
class MidoPort:
    """The keyboard's USB MIDI port (needs mido + python-rtmidi)."""
    def __init__(self, name=PORT):
        try: import mido
        except ImportError: raise Bad('this needs the mido MIDI library: python3 -m pip install mido python-rtmidi') from None
        self.mido = mido
        ins = [n for n in mido.get_input_names() if name in n]
        outs = [n for n in mido.get_output_names() if name in n]
        if not ins or not outs:
            raise Bad(f'no MIDI port named "{name}": is the keyboard plugged in and running DoggedUp?')
        self.i, self.o = mido.open_input(ins[0]), mido.open_output(outs[0])

    def send(self, msg): self.o.send(self.mido.Message('sysex', data=list(msg[1:-1])))

    def receive(self, timeout):
        end = time.time() + timeout
        while time.time() < end:
            m = self.i.poll()
            if m is None: time.sleep(0.001); continue
            if m.type == 'sysex': return bytes([0xF0, *m.data, 0xF7])
        return None

    def close(self): self.i.close(); self.o.close()


class Link:
    """Stop and wait: one request, then its reply (matched by the sequence number)."""
    def __init__(self, port): self.port, self.seq, self.sent = port, 0, 0

    def ask(self, cmd, data=b'', timeout=10.0):
        self.seq = (self.seq + 1) & 0x7F
        self.port.send(bytes([0xF0]) + SIG + bytes([cmd, self.seq]) + pack7(data) + b'\xF7')
        self.sent += 1
        end = time.time() + timeout
        while True:
            m = self.port.receive(max(0.0, end - time.time()))
            if m is None: raise Bad(f'no answer from the keyboard (request {cmd:#04x})')
            if len(m) < 7 or m[1:4] != SIG or m[5] != self.seq: continue
            d = unpack7(m[6:-1])
            if m[4] == C_ACK:
                if not d or d[0]: raise Bad(f'the keyboard says: {STATUS.get(d[0] if d else 1, "error")} (request {cmd:#04x})')
                return d
            if m[4] == cmd | 0x40: return d


def info(link):
    d = link.ask(C_INFO)
    if d[0] != PROTO:
        raise Bad(f'the keyboard speaks backup protocol {d[0]}, this tool {PROTO}: flash the firmware that comes with this tool')
    mask, unsaved = u16(d, 15), u16(d, 19)
    return {'firmware': d[1:6].decode('ascii', 'replace'), 'capacity': u32(d, 6), 'used_bytes': u32(d, 10),
            'current_pattern': d[14], 'patterns': [n + 1 for n in range(PATTERNS) if mask >> n & 1],
            'unsaved': [n + 1 for n in range(PATTERNS) if unsaved >> n & 1], 'setup': bool(d[17]), 'global': bool(d[18])}


def read_keyboard(link, log=print):
    i = info(link)
    log(f'keyboard: DoggedUp {i["firmware"]}, {len(i["patterns"])} patterns, {i["used_bytes"] / 1024:.1f} of '
        f'{i["capacity"] / 1024:.0f} KB in use')
    g, s = link.ask(C_GLOBAL), link.ask(C_SETUP)
    doc = {'format': FORMAT, 'version': VERSION, 'firmware': i['firmware'],
           'saved': datetime.datetime.now().isoformat(timespec='seconds'), 'current_pattern': i['current_pattern'] + 1,
           'global': g[2:2 + u16(g, 0)].hex(), 'setup': s[2:2 + u16(s, 0)].hex(), 'patterns': {}}
    for p in i['patterns']:
        n, entry = p - 1, {}
        for c, name in enumerate(COPIES):
            h = link.ask(C_PAT_HEAD, bytes([n, c]))
            if not h[2]: continue
            head = h[5:5 + u16(h, 3)]
            total, data = u16(head, 4) * 5, bytearray()
            while len(data) < total:
                d = link.ask(C_PAT_DATA, bytes([n, c]) + b32(len(data)) + bytes([min(DATA_MAX, total - len(data))]))
                if u32(d, 2) != len(data) or not d[6]: raise Bad(f'pattern {p}: the keyboard sent the wrong piece')
                data += d[7:7 + d[6]]
            if zlib.crc32(data) != u32(head, 6): raise Bad(f'pattern {p}: the notes came back damaged')
            entry[name] = {'head': head.hex(), 'events': data.hex()}
        if entry:
            doc['patterns'][str(p)] = entry
            log(f'  pattern {p:2d}: {pattern_line(entry)}')
    return doc


# ------------------------------------------------------------------ set files
def fields_ok(b, header):
    """A settings record: REC_FMT, header bytes, then (id, length, bytes) fields that end exactly at the end."""
    if not b: return True                         # none saved
    if len(b) < header or b[0] != REC_FMT: return False
    k = header
    while k < len(b):
        if k + 2 > len(b) or k + 2 + b[k + 1] > len(b): return False
        k += 2 + b[k + 1]
    return True


def settings_field(b, fid):
    """The bytes of numbered field fid in a settings blob (id, length, bytes ...), or None."""
    k = 0
    while k + 2 <= len(b):
        if b[k] == fid: return b[k + 2:k + 2 + b[k + 1]]
        k += 2 + b[k + 1]
    return None


def pattern_line(entry):
    """notes and tempo of a pattern's copy that counts (the working one if there is one), and whether it is unsaved"""
    head = bytes.fromhex((entry.get('work') or entry['saved'])['head'])
    bpm = settings_field(head[HEAD_FIXED:], 22)
    tempo = f', {u16(bpm, 0)} BPM' if bpm and len(bpm) >= 2 else ''
    return f'{u16(head, 4) // 2} notes{tempo}{", unsaved changes" if "work" in entry else ""}{"" if "saved" in entry else " (never saved)"}'


def check_doc(doc):
    """Everything a restore needs, checked before anything is sent. Returns (patterns, event bytes)."""
    if doc.get('format') != FORMAT: raise Bad('not a DoggedUp set file')
    if doc.get('version') != VERSION: raise Bad(f'set file format {doc.get("version")}: this tool reads {VERSION}')
    if not fields_ok(bytes.fromhex(doc.get('global', '')), 1): raise Bad('the device settings in the file are damaged')
    if not fields_ok(bytes.fromhex(doc.get('setup', '')), 2): raise Bad('the setup in the file is damaged')
    nbytes = 0
    for ns, entry in doc['patterns'].items():
        n = int(ns)
        if not 1 <= n <= PATTERNS: raise Bad(f'pattern number {n} (1-16)')
        if not entry or set(entry) - set(COPIES): raise Bad(f'pattern {n}: no copy, or an unknown one')
        for name, pat in entry.items():
            head, ev = bytes.fromhex(pat['head']), bytes.fromhex(pat['events'])
            if len(head) < HEAD_FIXED or head[0] != 2 or len(head) != HEAD_FIXED + head[12]: raise Bad(f'pattern {n}: unknown head')
            if not fields_ok(bytes([REC_FMT]) + head[HEAD_FIXED:], 1): raise Bad(f'pattern {n}: its settings are damaged')
            if not 0 < len(ev) == u16(head, 4) * 5 <= 2500 * 5: raise Bad(f'pattern {n}: wrong number of notes')
            if zlib.crc32(ev) != u32(head, 6): raise Bad(f'pattern {n} ({name}): the notes are damaged (CRC)')
            nbytes += len(ev)
    return len(doc['patterns']), nbytes


def describe(doc, log=print):
    npat, nb = check_doc(doc)
    log(f'DoggedUp {doc["firmware"]} set from {doc["saved"]}: {npat} patterns, {nb / 1024:.1f} KB of notes'
        f'{", setup" if doc["setup"] else ""}{", menu settings" if doc["global"] else ""}; it was on pattern {doc["current_pattern"]}')
    for ns in sorted(doc['patterns'], key=int):
        log(f'  pattern {int(ns):2d}: {pattern_line(doc["patterns"][ns])}')


def restore(link, doc, only=None, include_global=True, include_setup=True, log=print):
    check_doc(doc)
    pats = sorted(only) if only else list(range(1, PATTERNS + 1))
    if only: include_global = include_setup = False        # some patterns only: the rest of the set stays
    i = info(link)
    need = sum(len(bytes.fromhex(c['events'])) + 64 for p in pats for c in doc['patterns'].get(str(p), {}).values())
    log(f'keyboard: DoggedUp {i["firmware"]}, {i["used_bytes"] / 1024:.1f} of {i["capacity"] / 1024:.0f} KB in use; '
        f'the restore brings {need / 1024:.1f} KB')
    if need > i['capacity']:                       # before C_BEGIN: the keyboard keeps what it has
        raise Bad(f'this set needs {need / 1024:.1f} KB and the keyboard holds {i["capacity"] / 1024:.0f} KB: nothing was sent. '
                  'Restore some of its patterns with --only')
    link.ask(C_BEGIN)
    ok = False
    try:
        if include_global:
            g = bytes.fromhex(doc['global']); link.ask(C_PUT_GLOBAL, b16(len(g)) + g); log('  menu settings')
        if include_setup:
            s = bytes.fromhex(doc['setup']); link.ask(C_PUT_SETUP, b16(len(s)) + s); log('  setup')
        for p in pats:
            n, entry = p - 1, doc['patterns'].get(str(p), {})
            for c, name in enumerate(COPIES):
                pat = entry.get(name)
                if not pat:
                    link.ask(C_PUT_EMPTY, bytes([n, c]), timeout=30); continue   # not in the set: not here either
                head, ev = bytes.fromhex(pat['head']), bytes.fromhex(pat['events'])
                link.ask(C_PUT_HEAD, bytes([n, c]) + b16(len(head)) + head)
                for off in range(0, len(ev), DATA_MAX):
                    piece = ev[off:off + DATA_MAX]
                    link.ask(C_PUT_DATA, bytes([n, c]) + b32(off) + bytes([len(piece)]) + piece)
                link.ask(C_PUT_END, bytes([n, c]), timeout=30)
            if entry: log(f'  pattern {p:2d}')
        ok = True
    finally:
        try: link.ask(C_END)                       # the keyboard loads its setup and pattern again
        except Bad:
            if ok: raise                           # else the first error is the one to report
    return pats


def load(path):
    with open(path) as f: return json.load(f)


def default_path(): return os.path.join(ROOT, 'backup', datetime.datetime.now().strftime('set-%Y%m%d-%H%M%S.json'))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest='cmd', required=True)
    b = sp.add_parser('backup', help='save the set to a file')
    b.add_argument('file', nargs='?')
    ls = sp.add_parser('list', help='what a set file (or the keyboard) holds')
    ls.add_argument('file', nargs='?')
    r = sp.add_parser('restore', help='send a set to the keyboard (dry run without --write)')
    r.add_argument('file'); r.add_argument('--write', action='store_true')
    r.add_argument('--only', help='pattern numbers, e.g. 3,7'); r.add_argument('--no-global', action='store_true')
    r.add_argument('--no-setup', action='store_true')
    for s in (b, ls, r): s.add_argument('--port', default=PORT, help='MIDI port name to look for')
    a = ap.parse_args(argv)
    try:
        if a.cmd == 'list' and a.file:
            describe(load(a.file)); return 0
        if a.cmd == 'restore':
            doc = load(a.file)
            describe(doc)
            only = {int(x) for x in a.only.split(',')} if a.only else None
            if only and not all(1 <= p <= PATTERNS for p in only): raise Bad('--only takes pattern numbers 1-16')
            if not a.write:
                what = f'patterns {", ".join(map(str, sorted(only)))}' if only else 'the whole set'
                print(f'dry run: nothing sent. Add --write to restore {what} (it replaces what the keyboard holds).'); return 0
        port = MidoPort(a.port)
        try:
            link = Link(port)
            if a.cmd == 'list':
                i = info(link)
                print(f'keyboard: DoggedUp {i["firmware"]}, on pattern {i["current_pattern"] + 1}, '
                      f'{i["used_bytes"] / 1024:.1f} of {i["capacity"] / 1024:.0f} KB in use')
                print(f'  patterns: {", ".join(map(str, i["patterns"])) or "none"}')
            elif a.cmd == 'backup':
                doc = read_keyboard(link)
                path = a.file or default_path()
                os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
                with open(path, 'w') as f: json.dump(doc, f, indent=1)
                check_doc(load(path))              # what was written reads back whole
                print(f'saved {rel(path)}')
            else:
                done = restore(link, doc, only=only, include_global=not a.no_global, include_setup=not a.no_setup)
                print(f'restored {len(done)} patterns')
        finally:
            port.close()
    except (Bad, OSError, ValueError, KeyError) as e:
        print(f'error: {e}', file=sys.stderr); return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
