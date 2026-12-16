#!/usr/bin/env python3
"""Back up and restore the 17 programs of an Akai MPK mini IV running Akai's STOCK firmware, via SysEx.

  python3 tools/mpk_backup.py                            # -> backup/programs-YYYYMMDD-HHMMSS.syx + .json index
  python3 tools/mpk_backup.py restore FILE.syx           # dry run: check the file, show what would be sent
  python3 tools/mpk_backup.py restore FILE.syx --write   # send them back (stock firmware running)

Request  F0 47 00 5D 66 00 01 <p> F7         p = 0 (current program, RAM) .. 16 (stored programs)
Reply    F0 47 00 5D 67 02 14 <p> <275> F7   284 bytes with F0 and F7: the 14-bit length 0x114 covers p + 275 bytes
Restore  the same bytes with 0x64 for 0x67   p = 0 edits the current program, 1..16 rewrite its flash page
A firmware update erases programs 1-16 and the arp patterns (not covered here): back up before the first flash.
Source: open-mpk4 docs/hardware/hardware-map.md section 8 (MIT).
"""
import argparse, datetime, hashlib, json, os, sys, time

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
HDR = bytes([0xF0, 0x47, 0x00, 0x5D])
GET, DUMP, PUT = 0x66, 0x67, 0x64
LEN = 0x114                   # p + 275 program bytes
MSG_LEN = 7 + LEN + 1         # F0 47 00 5D 67 02 14 ... F7 = 284
PROGRAMS = range(17)


def request(p): return HDR + bytes([GET, 0x00, 0x01, p, 0xF7])
def name(m): return m[8:24].split(b'\0')[0].decode('ascii', 'replace').strip()
def to_put(m): return m[:4] + bytes([PUT]) + m[5:]
def rel(path): r = os.path.relpath(path); return os.path.abspath(path) if r.startswith('..') else r


def dump_error(m, p=None):
    """Why `m` is not a well-formed 0x67 program dump (for program p) - None if it is."""
    if len(m) != MSG_LEN: return f'{len(m)} bytes, expected {MSG_LEN}'
    if m[:7] != HDR + bytes([DUMP, LEN >> 7, LEN & 0x7F]): return f'header {m[:7].hex(" ")} is not f0 47 00 5d 67 02 14'
    if m[-1] != 0xF7 or any(b & 0x80 for b in m[1:-1]): return 'not a well-formed SysEx message'
    if m[7] not in PROGRAMS or (p is not None and m[7] != p): return f'program {m[7]}, expected {"0..16" if p is None else p}'
    return None


def split_syx(data):
    msgs, o = [], 0
    while o < len(data):
        if data[o] != 0xF0: raise ValueError(f'byte {o}: expected F0, got {data[o]:02X}')
        e = data.find(b'\xF7', o)
        if e < 0: raise ValueError(f'byte {o}: message without F7')
        msgs.append(data[o:e + 1]); o = e + 1
    return msgs


def check_file(data):
    """The program dumps of a backup file; refused unless every message is a well-formed dump and none repeats."""
    try: msgs = split_syx(data)
    except ValueError as e: sys.exit(f'not a .syx file: {e}')
    if not msgs: sys.exit('no program dumps in the file')
    seen = set()
    for i, m in enumerate(msgs):
        err = dump_error(m)
        if err: sys.exit(f'message {i + 1}: {err} - refusing to restore anything')
        if m[7] in seen: sys.exit(f'program {m[7]} appears twice - refusing to restore anything')
        seen.add(m[7])
    return msgs


class Midi:
    def __init__(self, port=None):
        import mido
        self.mido, want = mido, port or 'MPK mini IV'
        outs = [n for n in mido.get_output_names() if want in n]
        ins = [n for n in mido.get_input_names() if want in n]
        if not outs or not ins:
            sys.exit(f'no MIDI port whose name contains "{want}": is the MPK plugged in and running the stock firmware?')
        self.name = outs[0]
        self.i, self.o = mido.open_input(outs[0] if outs[0] in ins else ins[0]), mido.open_output(outs[0])
    def send(self, msg): self.o.send(self.mido.Message('sysex', data=msg[1:-1]))
    def ask(self, msg, p, wait=1.0):
        """Send `msg`; the first 0x67 dump of program p that arrives within `wait` s (None if none)."""
        for _ in self.i.iter_pending(): pass
        self.send(msg); t = time.time()
        while time.time() - t < wait:
            for m in self.i.iter_pending():
                b = bytes(m.bytes()) if m.type == 'sysex' else b''
                if b[:5] == HDR + bytes([DUMP]) and len(b) > 7 and b[7] == p: return b
            time.sleep(0.005)
        return None
    def close(self): self.i.close(); self.o.close()


def read_program(midi, p):
    for _ in range(2):
        m = midi.ask(request(p), p)
        if m is not None:
            err = dump_error(m, p)
            if err: sys.exit(f'program {p}: unexpected reply ({err}) - is this the stock firmware?')
            return m
    sys.exit(f'program {p}: no reply. This needs the STOCK firmware running (not update mode, not DoggedUp).')


def backup(port):
    midi = Midi(port)
    print(f'reading programs 0-16 from "{midi.name}" (0 = current program)')
    dumps = []
    for p in PROGRAMS:
        dumps.append(read_program(midi, p)); print(f'  {p:2d}  {name(dumps[-1])}')
    midi.close()
    stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    base = os.path.join(ROOT, 'backup', f'programs-{stamp}')
    os.makedirs(os.path.dirname(base), exist_ok=True)
    syx = b''.join(dumps)
    with open(base + '.syx', 'wb') as f: f.write(syx)
    with open(base + '.json', 'w') as f: json.dump({'created': stamp, 'port': midi.name, 'file': os.path.basename(base) + '.syx',
               'sha256': hashlib.sha256(syx).hexdigest(), 'programs': {str(m[7]): name(m) for m in dumps}},
                                              f, indent=2)
    print(f'saved {rel(base)}.syx ({len(dumps)} programs, {len(syx)} bytes) + .json index')


def restore(path, write_it, port):
    with open(path, 'rb') as f: dumps = check_file(f.read())
    print(f'{rel(path)}: {len(dumps)} program dumps OK, would send (0x64 = write program):')
    for m in dumps: print(f'  {m[7]:2d}  {name(m):16}  {to_put(m)[:8].hex(" ")} ... f7  ({len(m)} bytes)')
    if not write_it: print('dry run only: no MIDI port was opened. Add --write to send them (stock firmware running).'); return
    midi = Midi(port)
    read_program(midi, dumps[0][7])          # the unit must answer the stock program request before anything is written
    bad = []
    for m in dumps:
        midi.send(to_put(m)); time.sleep(0.5)   # 1..16: the stock app rewrites the program page and its mirror
        same = read_program(midi, m[7])[7:-1] == m[7:-1]
        bad += [] if same else [m[7]]
        print(f'  {m[7]:2d}  {name(m):16}  ' + ('written, reads back identical' if same else 'WRITTEN, READS BACK DIFFERENT'))
    midi.close()
    if bad: sys.exit(f'programs {bad} read back different from {rel(path)}')
    print(f'restored {len(dumps)} programs')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--port', help='MIDI port name to look for (default "MPK mini IV")')
    sp = ap.add_subparsers(dest='cmd')
    b, r = sp.add_parser('backup', help='save programs 0-16 (default)'), sp.add_parser('restore', help='send a backup back')
    for s in (b, r): s.add_argument('--port', default=argparse.SUPPRESS, help='MIDI port name to look for')
    r.add_argument('file'); r.add_argument('--write', action='store_true', help='really send (default: dry run)')
    a = ap.parse_args()
    if a.cmd == 'restore': restore(a.file, a.write, a.port)
    else: backup(a.port)
