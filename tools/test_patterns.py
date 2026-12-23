#!/usr/bin/env python3
"""Tests of tools/mpk_patterns.py against the keyboard's own storage and backup code built for the computer
(firmware/test/sim_device.c, `make -C firmware sim`, which this runs). No USB, no MIDI, no network.

  python3 tools/test_patterns.py

Back up, wipe (as a firmware update does), restore: the set comes back byte for byte, tempo and all. A full restore
makes the keyboard's set the file's (patterns the file lacks are emptied); --only touches only those patterns. A
damaged file is refused before anything is sent; the keyboard refuses damaged or out-of-order data, ends a restore
left hanging, and a keyboard on another protocol is refused.
"""
import contextlib, io, json, os, random, subprocess, sys, tempfile, unittest
from unittest import mock

sys.modules.update(mido=None, rtmidi=None)                  # any MIDI port opening fails: only the simulator is used
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mpk_patterns as P  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, '..'))
SIM = os.path.join(ROOT, 'firmware', 'build', 'sim_device')
TMP = tempfile.mkdtemp(prefix='doggedup-sets-')
quiet = lambda *a, **k: None                                   # noqa: E731


def setUpModule():
    subprocess.run(['make', '-s', '-C', os.path.join(ROOT, 'firmware'), 'sim'], check=True)


class Sim:
    """The simulated keyboard, as a port for mpk_patterns.Link."""
    def __init__(self):
        self.p = subprocess.Popen([SIM], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.replies, self.sent = [], 0

    def cmd(self, line):
        self.p.stdin.write(line + '\n'); self.p.stdin.flush()
        out = []
        while True:
            ln = self.p.stdout.readline()
            if not ln: raise RuntimeError('the simulator stopped')
            ln = ln.strip()
            if ln == 'OK': return out
            out.append(ln)

    def send(self, msg):
        self.sent += 1
        self.replies += [bytes.fromhex(ln[2:]) for ln in self.cmd('S ' + msg.hex()) if ln.startswith('R ')]

    def receive(self, timeout): return self.replies.pop(0) if self.replies else None
    def state(self): return self.cmd('STATE')
    def cur(self): return [int(x) for x in self.cmd('CUR')[0].split()[1:]]

    def close(self):
        self.p.stdin.write('QUIT\n'); self.p.stdin.close(); self.p.wait(10); self.p.stdout.close()


def patterns_of(state): return {(int(ln.split()[1]), int(ln.split()[2])): ln for ln in state if ln.startswith('A ')}
def record(state, kind): return next((ln for ln in state if ln.startswith(kind + ' ')), None)


class T(unittest.TestCase):
    def setUp(self): self.sims = []
    def tearDown(self):
        for s in self.sims: s.close()

    def sim(self, fill=None):
        s = Sim(); self.sims.append(s)
        if fill: s.cmd(f'FILL {fill[0]} {fill[1]}')
        return s

    def backup(self, s):
        doc = P.read_keyboard(P.Link(s), log=quiet)
        path = os.path.join(TMP, f'set{random.randrange(10**9)}.json')
        with open(path, 'w') as f: json.dump(doc, f)
        return P.load(path), path

    def test_pack7(self):
        r = random.Random(5)
        for n in list(range(0, 30)) + [191, 192, 300]:
            d = r.randbytes(n)
            self.assertEqual(P.unpack7(P.pack7(d)), d)
            self.assertTrue(all(b < 0x80 for b in P.pack7(d)))

    def test_backup_wipe_restore(self):
        s = self.sim((7, 14))
        before, cur = s.state(), s.cur()[0]
        self.assertGreater(len(patterns_of(before)), 6)
        doc, _ = self.backup(s)
        self.assertEqual(P.check_doc(doc)[0], len({n for n, c in patterns_of(before)}))
        s.cmd('WIPE')                                           # a firmware update
        self.assertEqual(s.state(), [])
        P.restore(P.Link(s), doc, log=quiet)
        self.assertEqual(s.state(), before)                     # records byte for byte, patterns' notes by CRC
        self.assertEqual(s.cur(), [cur, 1, 0])                  # back on the same pattern; the restore ended cleanly
        self.assertEqual(s.cmd('SETUP')[0].split()[1], '1')     # the setup loads
        for ns, entry in doc['patterns'].items():               # each pattern brings its tempo and effects
            for c, name in enumerate(P.COPIES):
                if name not in entry: continue
                head = bytes.fromhex(entry[name]['head'])
                bpm, echo = P.settings_field(head[P.HEAD_FIXED:], 22), P.settings_field(head[P.HEAD_FIXED:], 31)
                got = s.cmd(f'PAT {int(ns) - 1} {c}')[0].split()
                self.assertEqual((int(got[2]), int(got[4])), (P.u16(bpm, 0), echo[0]))

    def test_full_restore_replaces_the_set(self):
        a, b = self.sim((7, 6)), self.sim((9, 10))
        sa = a.state()
        doc, _ = self.backup(a)
        P.restore(P.Link(b), doc, log=quiet)
        self.assertEqual(b.state(), sa)                         # patterns A lacks are emptied on B

    def test_only_some_patterns(self):
        a, b = self.sim((7, 10)), self.sim((9, 10))
        sa, sb = a.state(), b.state()
        doc, _ = self.backup(a)
        full = sorted({n for n, c in patterns_of(sa)})
        pick = full[:2] + [n for n in range(16) if n not in full][:1]   # two with notes, one empty
        P.restore(P.Link(b), doc, only={n + 1 for n in pick}, log=quiet)
        after, pa, pb = b.state(), patterns_of(sa), patterns_of(sb)
        for n in range(16):
            for c in range(2):
                want = pa.get((n, c)) if n in pick else pb.get((n, c))
                self.assertEqual(patterns_of(after).get((n, c)), want, f'pattern {n + 1} copy {c}')
        self.assertEqual(record(after, 'S'), record(sb, 'S'))   # its own setup and menu settings stay
        self.assertEqual(record(after, 'G'), record(sb, 'G'))

    def test_no_global_no_setup(self):
        a, b = self.sim((7, 6)), self.sim((9, 6))
        sa, sb = a.state(), b.state()
        doc, _ = self.backup(a)
        P.restore(P.Link(b), doc, include_global=False, include_setup=False, log=quiet)
        after = b.state()
        self.assertEqual(patterns_of(after), patterns_of(sa))
        self.assertEqual((record(after, 'G'), record(after, 'S')), (record(sb, 'G'), record(sb, 'S')))

    def test_damaged_file_sends_nothing(self):
        s = self.sim((7, 4))
        doc, _ = self.backup(s)
        s.sent = 0
        pat = next(iter(next(iter(doc['patterns'].values())).values()))
        ev = bytearray(bytes.fromhex(pat['events'])); ev[3] ^= 0x10; pat['events'] = ev.hex()
        with self.assertRaisesRegex(P.Bad, 'damaged'): P.restore(P.Link(s), doc, log=quiet)
        self.assertEqual(s.sent, 0)

    def test_set_too_big_changes_nothing(self):
        a, b = self.sim((7, 6)), self.sim((9, 6))
        sb = b.state()
        doc, _ = self.backup(a)
        small = {**P.info(P.Link(b)), 'capacity': 1024}         # as if the keyboard held only 1 KB
        with mock.patch.object(P, 'info', return_value=small), self.assertRaisesRegex(P.Bad, 'nothing was sent'):
            P.restore(P.Link(b), doc, log=quiet)
        self.assertEqual(b.state(), sb)

    def test_settings_from_a_later_firmware(self):
        """An unknown numbered field (a newer firmware's) is carried along and skipped; the known ones load."""
        a, b = self.sim((7, 4)), self.sim()
        doc, _ = self.backup(a)
        rec = bytes.fromhex(doc['setup'])
        ch1 = P.settings_field(rec[2:], 8)[0]                   # field 8: the tracks' channels, T1 first
        doc['setup'] = (rec[:2] + bytes([250, 3, 1, 2, 3]) + rec[2:]).hex()   # field 250 first, then the rest
        P.restore(P.Link(b), doc, log=quiet)
        found, got = b.cmd('SETUP')[0].split()[1:3]
        self.assertEqual((found, int(got)), ('1', ch1))

    def test_keyboard_refuses_damaged_settings(self):
        s = self.sim()
        link = P.Link(s)
        link.ask(P.C_BEGIN)
        bad = bytes([P.REC_FMT, 0, 22, 5, 1])                 # a field longer than what follows
        with self.assertRaisesRegex(P.Bad, 'data damaged'): link.ask(P.C_PUT_SETUP, P.b16(len(bad)) + bad)
        link.ask(P.C_END)
        self.assertEqual(s.state(), [])

    def test_pattern_pieces_in_order_only(self):
        a, s = self.sim((7, 8)), self.sim()
        doc, _ = self.backup(a)
        pat = next(pt for e in doc['patterns'].values() for pt in e.values() if len(pt['events']) > 2 * 2 * P.DATA_MAX)
        head, ev = bytes.fromhex(pat['head']), bytes.fromhex(pat['events'])
        link = P.Link(s)
        link.ask(P.C_BEGIN)
        link.ask(P.C_PUT_HEAD, bytes([3, 0]) + P.b16(len(head)) + head)
        with self.assertRaisesRegex(P.Bad, 'bad message'):      # the second piece before the first
            link.ask(P.C_PUT_DATA, bytes([3, 0]) + P.b32(P.DATA_MAX) + bytes([P.DATA_MAX]) + ev[P.DATA_MAX:2 * P.DATA_MAX])
        with self.assertRaisesRegex(P.Bad, 'data damaged'):     # ended before all the notes came
            link.ask(P.C_PUT_DATA, bytes([3, 0]) + P.b32(0) + bytes([P.DATA_MAX]) + ev[:P.DATA_MAX]); link.ask(P.C_PUT_END, bytes([3, 0]))
        link.ask(P.C_END)
        self.assertEqual(s.state(), [])

    def test_restore_left_hanging(self):
        a, s = self.sim((7, 4)), self.sim()
        doc, _ = self.backup(a)
        link = P.Link(s)
        link.ask(P.C_BEGIN)
        g = bytes.fromhex(doc['global'])
        link.ask(P.C_PUT_GLOBAL, P.b16(len(g)) + g)
        s.cmd('TIME 31000')                                     # the computer went away
        self.assertEqual(s.cur()[1:], [0, 1])                   # the keyboard ended it by itself
        with self.assertRaisesRegex(P.Bad, 'no restore running'): link.ask(P.C_PUT_GLOBAL, P.b16(len(g)) + g)
        P.restore(P.Link(s), doc, log=quiet)                    # and a new one works
        self.assertEqual(s.state(), a.state())

    def test_other_protocol_refused(self):
        class Old:                                              # a keyboard on 0.14's project protocol (1)
            def send(self, msg): self.seq = msg[5]
            def receive(self, timeout):
                return bytes([0xF0, *P.SIG, P.C_INFO | 0x40, self.seq]) + P.pack7(bytes([1]) + b'00.14' + bytes(15)) + b'\xF7'
        with self.assertRaisesRegex(P.Bad, 'protocol 1'): P.info(P.Link(Old()))

    def test_cli_file_only(self):
        s = self.sim((7, 5))
        _, path = self.backup(s)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(P.main(['list', path]), 0)
            self.assertEqual(P.main(['restore', path]), 0)     # dry run: no MIDI port is opened
            self.assertEqual(P.main(['restore', path, '--only', '2,5']), 0)
        self.assertIn('dry run', out.getvalue())
        with contextlib.redirect_stderr(io.StringIO()) as err, contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(P.main(['restore', path, '--write']), 1)   # no keyboard here: a clean error
            self.assertEqual(P.main(['restore', path, '--only', '17']), 1)
        self.assertIn('mido', err.getvalue())


if __name__ == '__main__':
    unittest.main(verbosity=1)
