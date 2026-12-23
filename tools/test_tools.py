#!/usr/bin/env python3
"""Offline tests of the tools: no USB, no MIDI, no network (hid and mido cannot even be imported here).

  python3 tools/test_tools.py

Uses stock/MPKminiIV_v1.41_stock.bin when it is there (and then also checks the facts the tools pin about it);
otherwise a synthetic stand-in with the same layout, the pins patched to match it.
"""
import contextlib, gzip, hashlib, io, os, random, struct, subprocess, sys, tempfile, unittest, urllib.request, zlib
from unittest import mock

sys.modules.update(hid=None, mido=None, rtmidi=None)         # any import of them fails: no device can be opened


def _no_net(*a, **k): raise AssertionError('the tests must not use the network or run programs')
urllib.request.urlopen = subprocess.run = _no_net

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkimage as M, mpk_flash as F, mpk_backup as B, get_stock_firmware as G  # noqa: E402

REAL = os.path.exists(M.STOCK)
TMP = tempfile.mkdtemp(prefix='doggedup-test-')
rnd = random.Random(1234)


def synthetic_stock():
    s = bytearray(b'\xff' * M.SIZE)
    boot = rnd.randbytes(M.BOOT - 1) + b'\x06'
    s[:M.BOOT] = s[M.BOOT:M.STAGE_END] = boot
    s[M.APP_OFF:0x2E200] = struct.pack('<II', 0x200115F0, 0x0802D48D) + rnd.randbytes(0x2E200 - M.APP_OFF - 8)
    s[0x2E200:0x39000] = bytes(0x39000 - 0x2E200)
    s[0x39000:0x3F000] = rnd.randbytes(0x6000)
    s[0x3F000:0x3F800] = bytes(0x800)
    s[0x3F800:0x3FFF0] = rnd.randbytes(0x7F0)
    s[0x3FFF0:0x3FFFE] = bytes.fromhex('09e8005dff020141ffffffffffff')
    s[M.CHECKSUM:] = struct.pack('>H', M.checksum(s))
    return bytes(s)


if REAL:
    STOCK = M.read(M.STOCK)
else:
    STOCK = synthetic_stock()
    M.STOCK = os.path.join(TMP, 'stock.bin'); M.write(M.STOCK, STOCK)
    M.STOCK_SHA256, M.BOOT_SHA256 = hashlib.sha256(STOCK).hexdigest(), hashlib.sha256(STOCK[:M.BOOT]).hexdigest()


def fake_app(n=40000, sp=0x20018000, rv=0x0800C1C1):
    return struct.pack('<II', sp, rv) + random.Random(n).randbytes(n - 8)


IMG = M.build(STOCK, fake_app(), (0x00, 0x01))


def mutate(img, off, data, fix_sum=True):
    b = bytearray(img); b[off:off + len(data)] = data
    if fix_sum: b[M.CHECKSUM:] = struct.pack('>H', M.checksum(b))
    return bytes(b)


def exits(test, fn, *a, want=''):
    with test.assertRaises(SystemExit) as cm, contextlib.redirect_stdout(io.StringIO()): fn(*a)
    test.assertIn(want, str(cm.exception.code)); return str(cm.exception.code)


class Stock(unittest.TestCase):
    @unittest.skipUnless(REAL, 'no stock image: run python3 tools/get_stock_firmware.py')
    def test_real_stock_facts(self):
        s = STOCK
        self.assertEqual(hashlib.sha256(s).hexdigest(), 'd196bc38d1f55b53c6ecc49c2401db0f94fc682b3317aa4f0af501c9c9db4c19')
        self.assertEqual(hashlib.sha256(s[:M.BOOT]).hexdigest(), M.BOOT_SHA256)
        # bootloader + staged copy = open-mpk4's independently pinned genuine v1.41 pair
        self.assertEqual(hashlib.sha256(s[:M.STAGE_END]).hexdigest(), '709d90ac544a9f5c4f1aced836b363d7d292be2582f54c37e75dc5aa6f8e64d0')
        self.assertEqual(s[:M.BOOT], s[M.BOOT:M.STAGE_END]); self.assertEqual((s[0x5FFF], s[0xBFFF]), (0x06, 0x06))
        # checksum rule (protocol doc: BE sum16 of 0x00000-0x3FFFD) reproduces the stored value; near misses do not
        self.assertEqual(M.stored_checksum(s), 0x1700); self.assertEqual(M.checksum(s), 0x1700)
        self.assertNotEqual(M.sum16(s[:0x3FFF0]), 0x1700); self.assertNotEqual(M.sum16(s), 0x1700)
        self.assertEqual(s[M.APP_VALID:M.APP_VALID + 2], b'\x00\x00')
        self.assertEqual(s[M.VIDPID:M.CHECKSUM].hex(), '09e8005dff020141ffffffffffff')

    def test_stock_passes_flasher_rules(self):
        self.assertEqual(F.problems(STOCK, STOCK), [])


class MkImage(unittest.TestCase):
    def test_layout(self):
        app = fake_app()
        img = IMG
        self.assertEqual(len(img), M.SIZE)
        self.assertEqual(img[:M.BOOT], STOCK[:M.BOOT]); self.assertEqual(img[M.BOOT:M.STAGE_END], STOCK[:M.BOOT])
        self.assertEqual(hashlib.sha256(img[:M.BOOT]).hexdigest(), M.BOOT_SHA256)
        self.assertEqual(img[M.APP_OFF:M.APP_OFF + len(app)], app)
        self.assertEqual(img[M.APP_OFF + len(app):M.APP_VALID], b'\xff' * (M.APP_VALID - M.APP_OFF - len(app)))
        self.assertEqual(img[M.APP_VALID:M.APP_VALID + 2], b'\x00\x00')
        self.assertEqual(img[M.APP_VALID + 2:M.LAST_PAGE], b'\xff' * (M.LAST_PAGE - M.APP_VALID - 2))
        self.assertEqual(img[M.LAST_PAGE:M.VERSION], STOCK[M.LAST_PAGE:M.VERSION])
        self.assertEqual(img[M.VERSION:M.VERSION + 2], b'\x00\x01')
        self.assertEqual(img[M.VERSION + 2:M.CHECKSUM], STOCK[M.VERSION + 2:M.CHECKSUM])
        self.assertEqual(M.stored_checksum(img), M.sum16(img[:0x3FFFE]))
        self.assertEqual(F.problems(img, STOCK), [])

    def test_version_and_max_app(self):
        self.assertEqual(M.parse_version('12.34'), (0x12, 0x34))
        for bad in ('FF.00', '1.2', '0a.00', '00.001', '00-01'): exits(self, M.parse_version, bad, want='version')
        exits(self, M.build, STOCK, fake_app(), (0xFF, 0x01), want='BCD')
        img = M.build(STOCK, fake_app(M.APP_MAX), (0x01, 0x00))      # fills 0x0C000-0x29FFF exactly
        self.assertEqual(img[0x2A000:M.APP_VALID], b'\xff' * (M.APP_VALID - 0x2A000))
        self.assertEqual(F.problems(img, STOCK), [])                  # and the flasher takes it

    def test_refusals(self):
        exits(self, M.build, STOCK, fake_app(M.APP_MAX + 8), want='app is')
        exits(self, M.build, STOCK, b'\x00' * 7, want='app is')
        for sp in (0x20000000, 0x20018004, 0x10000000, 0x20017FFE): exits(self, M.build, STOCK, fake_app(sp=sp), want='SP')
        for rv in (0x0800C1C0, 0x0800BFF1, 0x0802C001, 0x0800C000 + 40001): exits(self, M.build, STOCK, fake_app(rv=rv), want='reset')
        exits(self, M.build, mutate(STOCK, 0x100, b'\x5a', False), fake_app(), want='SHA-256')
        exits(self, M.build, STOCK[:-1], fake_app(), want='SHA-256')


class FlashRules(unittest.TestCase):
    def refused(self, img, want):
        e = F.problems(img, STOCK)
        self.assertTrue(any(want in x for x in e), f'{want!r} not in {e}')
        exits(self, F.validate, img, STOCK, want='REFUSED')

    def test_size(self):
        self.refused(IMG[:-1], '256 KiB'); self.refused(IMG + b'\xff', '256 KiB')

    def test_boot_region(self):
        for off in (0x0000, 0x5FFF, 0x6000, 0xBFFF): self.refused(mutate(IMG, off, bytes([IMG[off] ^ 1])), '0x0000-0xBFFF')

    def test_app_valid(self):
        for v in (b'\xff\xff', b'\x00\xff', b'\xff\x00', b'\x01\x00', b'\x00\x5a'): self.refused(mutate(IMG, M.APP_VALID, v), 'app-valid')

    def test_version(self):
        for v in (b'\xff\x01', b'\x00\xff', b'\xff\xff'): self.refused(mutate(IMG, M.VERSION, v), 'version')

    def test_trailer_layout_checksum_vectors(self):
        self.refused(mutate(IMG, M.VIDPID, b'\x09\xe8\x00\x49'), 'trailer')
        self.refused(mutate(IMG, M.LAYOUT, b'\x03'), 'layout byte')
        self.refused(mutate(IMG, M.CHECKSUM, struct.pack('>H', (M.stored_checksum(IMG) + 1) & 0xFFFF), False), 'checksum')
        self.refused(mutate(IMG, M.APP_OFF, struct.pack('<I', 0x20018004)), 'vector')
        self.refused(mutate(IMG, M.APP_OFF + 4, struct.pack('<I', 0x0803F001)), 'vector')

    def test_dry_run_opens_nothing(self):
        path = os.path.join(TMP, 'img.bin'); M.write(path, IMG)
        for p in (path, 'stock'):
            out = io.StringIO()
            with mock.patch.object(F, 'Dev', side_effect=AssertionError('opened a device')), contextlib.redirect_stdout(out):
                F.flash(p, False)
            for s in ('image OK', '16384 x C2', 'first 55 4f c2 00 00 00 00 00 00', 'dry run only'): self.assertIn(s, out.getvalue())
        self.assertIn("stock v1.41", out.getvalue())
        bad = os.path.join(TMP, 'bad.bin'); M.write(bad, mutate(IMG, M.APP_VALID, b'\xff\xff'))
        exits(self, F.flash, bad, True, want='REFUSED')      # refused before any device is looked for, even with --write


class Packets(unittest.TestCase):
    def test_every_packet(self):
        pk = F.packets(IMG)
        self.assertEqual([o for o, _ in pk], list(range(0, M.SIZE, 16)))
        self.assertEqual(len(pk), 16384); self.assertEqual(pk[-1][0], 0x3FFF0)
        for off, p in pk:
            self.assertEqual(len(p), 32); self.assertEqual(p[:3], b'\x55\x4f\xc2')
            self.assertEqual(struct.unpack('>I', p[3:7])[0], off)
            self.assertEqual((p[7], p[8]), (0, (off >> 4) & 0x3F))
            self.assertEqual(p[9:25], IMG[off:off + 16]); self.assertEqual(p[25:30], bytes(5))
            self.assertEqual(struct.unpack('>H', p[30:32])[0], sum(p[9:25]) & 0xFFFF)

    def test_known_packet(self):
        self.assertEqual(F.c2(0x3FFF0, bytes(range(16))).hex(),
                         '554fc20003fff0003f' + bytes(range(16)).hex() + '00' * 5 + '0078')
        self.assertEqual(F.c2(0x1230, b'\xff' * 16)[30:32], b'\x0f\xf0')
        self.assertEqual(F.cmd(0xC4), b'\x55\x4f\xc4' + bytes(29))


class SimBootloader:
    """Akai's v1.41 bootloader as docs/hardware/update-protocol.md describes it: C1 erases 0x6000-0x3EFFF; C2 below
    0x6000 and in 0x3F000-0x3F7FF is acked and ignored, 0x6000-0x3EFFF is programmed at once, 0x3F800-0x3FFFF goes to
    uninitialised staging RAM committed by the packet at 0x3FFF0 (device header 0x00-0x2B kept, 0x2C-0x7EF kept when
    the layout byte matches); bad sum or >= 0x40000: E2; C3 jumps to the app; C4 returns flash 0x3FFF6/7."""
    def __init__(self, flash, fail_at=None, timeout_at=None, lose_commit=False, erase_hangs=False, ctrl_c_at=None):
        self.flash, self.mode, self.log, self.offs = bytearray(flash), 'bootloader', [], []
        self.staging, self.staged, self.erased = bytearray(rnd.randbytes(0x800)), set(), False
        self.fail_at, self.timeout_at, self.lose_commit, self.erase_hangs = fail_at, timeout_at, lose_commit, erase_hangs
        self.ctrl_c_at = ctrl_c_at

    @staticmethod
    def reply(status, extra=b''):
        r = bytearray(32); r[:3] = bytes([0x55, 0x49, status]); r[3:3 + len(extra)] = extra; return bytes(r)

    def xfer(self, pkt, timeout_ms=2000):
        assert len(pkt) == 32 and pkt[:2] == b'\x55\x4f', pkt.hex()
        c = pkt[2]; self.log.append(c)
        if self.mode == 'app':
            if c == 0xC4: return self.reply(0xE4)
            raise TimeoutError('the app does not answer this')
        if c == 0xC4:
            r = bytearray(self.reply(0xF4, self.flash[0x3FFF6:0x3FFF8])); r[31] = 2; return bytes(r)
        if c == 0xC1:
            assert timeout_ms >= 30000, 'erase needs >= 30 s'
            if self.erase_hangs: raise TimeoutError('no reply within 30 s')
            self.flash[0x6000:0x3F000] = b'\xff' * (0x3F000 - 0x6000); self.erased = True
            return self.reply(0xF1)
        if c == 0xC3:
            self.mode = 'app'; return self.reply(0xF3)
        if c != 0xC2: raise TimeoutError('no reply')
        off, data = struct.unpack('>I', pkt[3:7])[0], pkt[9:25]
        self.offs.append(off)
        if off == self.timeout_at: raise TimeoutError('no reply within 2 s')
        if off == self.ctrl_c_at: raise KeyboardInterrupt
        if off == self.fail_at or struct.unpack('>H', pkt[30:32])[0] != sum(data) & 0xFFFF or off >= 0x40000:
            return self.reply(0xE2)
        if off < 0x6000 or 0x3F000 <= off < 0x3F800: return self.reply(0xF2)
        if off < 0x3F000:
            assert self.erased and self.flash[off:off + 16] == b'\xff' * 16, f'programming non-erased flash at {off:#x}'
            self.flash[off:off + 16] = data; return self.reply(0xF2)
        i = off - 0x3F800
        self.staging[i:i + 16] = data; self.staged.update(range(i, i + 16))
        if off == 0x3FFF0:
            assert len(self.staged) == 0x800, 'last page committed with uninitialised staging RAM'
            st, fl = self.staging, self.flash
            st[0:0x2C] = fl[0x3F800:0x3F82C]
            if st[0x7F5] == fl[0x3FFF5]: st[0x2C:0x7F0] = fl[0x3F82C:0x3FFF0]
            if not self.lose_commit: fl[0x3F800:] = st
        return self.reply(0xF2)

    def close(self): pass


def old_device(layout=0x02):
    """What a unit could hold before the update: its own bootloader, header, settings and backup page."""
    old = bytearray(rnd.randbytes(M.SIZE))
    old[M.LAYOUT] = layout; old[M.VERSION:M.VERSION + 2] = b'\x01\x27'
    return bytes(old)


def run_write(sim, img):
    out = io.StringIO()
    with mock.patch.object(F.time, 'sleep'), contextlib.redirect_stdout(out): F.write(sim, img, reopen=lambda: sim)
    return out.getvalue()


class Flash(unittest.TestCase):
    def check(self, img, layout):
        old = old_device(layout)
        sim = SimBootloader(old)
        out = run_write(sim, img)
        f, keep = bytes(sim.flash), layout == img[M.LAYOUT]
        self.assertEqual(f[0x00000:0x06000], old[0x00000:0x06000])              # the unit's bootloader: never written
        self.assertEqual(f[0x06000:0x3F000], img[0x06000:0x3F000])              # erased, then written from the image
        self.assertEqual(f[0x3F000:0x3F800], old[0x3F000:0x3F800])              # settings backup: never written
        self.assertEqual(f[0x3F800:0x3F82C], old[0x3F800:0x3F82C])              # serials + wheel calibration: kept
        self.assertEqual(f[0x3F82C:0x3FFF0], (old if keep else img)[0x3F82C:0x3FFF0])   # settings: by layout byte
        self.assertEqual(f[0x3FFF0:], img[0x3FFF0:])                            # trailer, version, checksum
        self.assertEqual(sim.offs, list(range(0, M.SIZE, 16)))
        self.assertEqual(sim.log, [0xC4, 0xC1] + [0xC2] * 16384 + [0xC4, 0xC3, 0xC4])
        self.assertIn(f'v{M.version_str(img)} read back', out); self.assertIn('re-probe: app', out)

    def test_doggedup_image(self):
        self.check(IMG, 0x02); self.check(IMG, 0x01)

    def test_way_back_to_stock(self):
        self.check(STOCK, 0x02)

    def test_device_running_app(self):
        sim = SimBootloader(old_device()); sim.mode = 'app'
        exits(self, F.write, sim, IMG, want='update mode')
        self.assertEqual(sim.log, [0xC4])                                         # nothing but the probe was sent

    def aborted(self, sim, want):
        with mock.patch.object(F.time, 'sleep'): msg = exits(self, F.write, sim, IMG, want=want)
        self.assertIn('SHIFT + UNDO', msg); self.assertIn('retry is safe', msg)
        self.assertNotIn(0xC3, sim.log)
        return sim

    def test_aborts(self):
        sim = self.aborted(SimBootloader(old_device(), fail_at=0x20000), 'write refused at 0x20000')
        self.assertEqual(sim.flash[M.APP_VALID], 0xFF)            # stopped before 0x38FF0: stays in update mode by itself
        self.assertEqual(sim.offs[-1], 0x20000)
        self.aborted(SimBootloader(old_device(), timeout_at=0x3F800), 'write stopped at 0x3f800')
        self.aborted(SimBootloader(old_device(), lose_commit=True), 'version readback')
        self.aborted(SimBootloader(old_device(), ctrl_c_at=0x39000), 'interrupted')
        sim = self.aborted(SimBootloader(old_device(), erase_hangs=True), 'erase')
        self.assertEqual(sim.log, [0xC4, 0xC1])

    def test_bad_checksum_is_e2(self):
        sim = SimBootloader(old_device()); sim.erased = True
        p = bytearray(F.c2(0x10000, b'\x01' * 16)); p[31] ^= 1
        self.assertEqual(sim.xfer(bytes(p))[2], 0xE2)


def dump(p, name=b'USER1'):
    body = name.ljust(16, b'\0') + bytes(random.Random(p).randrange(128) for _ in range(259))
    return B.HDR + bytes([0x67, 0x02, 0x14, p]) + body + b'\xf7'


class Backup(unittest.TestCase):
    def test_messages(self):
        self.assertEqual(B.request(5).hex(), 'f047005d66000105f7')
        m = dump(3)
        self.assertEqual(len(m), 284); self.assertIsNone(B.dump_error(m, 3)); self.assertEqual(B.name(m), 'USER1')
        self.assertEqual(B.to_put(m), m[:4] + b'\x64' + m[5:])
        for bad, want in ((m[:-2] + b'\xf7', 'bytes'), (m[:4] + b'\x66' + m[5:], 'header'), (m[:20] + b'\x80' + m[21:], 'SysEx'),
                          (m[:-1] + b'\x00', 'SysEx')):
            self.assertIn(want, B.dump_error(bad))
        self.assertIn('expected 4', B.dump_error(m, 4)); self.assertIn('0..16', B.dump_error(dump(17)))

    def test_file(self):
        data = b''.join(dump(p, b'P%d' % p) for p in range(17))
        self.assertEqual([m[7] for m in B.check_file(data)], list(range(17)))
        exits(self, B.check_file, data + dump(3), want='twice')
        exits(self, B.check_file, data[:-1], want='F7')
        exits(self, B.check_file, b'\x00' + data, want='F0')
        exits(self, B.check_file, b'', want='no program')
        path = os.path.join(TMP, 'programs.syx'); M.write(path, data)
        out = io.StringIO()
        with mock.patch.object(B, 'Midi', side_effect=AssertionError('opened MIDI')), contextlib.redirect_stdout(out):
            B.restore(path, False, None)
        self.assertIn('17 program dumps OK', out.getvalue()); self.assertIn('dry run only', out.getvalue())


def odc(files):
    out = b''
    for name, data in list(files.items()) + [('TRAILER!!!', b'')]:
        n = name.encode() + b'\0'
        out += b'070707' + b'000000' * 2 + b'%06o' % 0o100644 + b'000000' * 4 + b'%011o' % 0 + b'%06o' % len(n) + b'%011o' % len(data) + n + data
    return out


def xar(payload, member='FirmwareContent.pkg'):
    sha = lambda b: hashlib.sha1(b).hexdigest()
    toc = (f'<xar><toc><checksum style="sha1"><offset>0</offset><size>20</size></checksum>'
           f'<file id="1"><name>{member}</name><type>directory</type><file id="2"><name>Payload</name><type>file</type>'
           f'<data><offset>20</offset><length>{len(payload)}</length><size>{len(payload)}</size>'
           f'<encoding style="application/octet-stream"/><archived-checksum style="sha1">{sha(payload)}</archived-checksum>'
           f'<extracted-checksum style="sha1">{sha(payload)}</extracted-checksum></data></file></file></toc></xar>').encode()
    z = zlib.compress(toc)
    return G.XAR_HEADER.pack(b'xar!', 28, 1, len(z), len(toc), 1) + z + hashlib.sha1(z).digest() + payload


class GetStock(unittest.TestCase):
    def test_from_file(self):
        payload = gzip.compress(odc({'./decoy.bin': b'\x00' * 100, './AD41_v1.41.bin': STOCK}))
        pkg = xar(payload)
        for blob in (pkg, payload, gzip.decompress(payload), STOCK): self.assertEqual(G.stock_from(blob), STOCK)
        bad = bytearray(pkg); bad[-1000] ^= 1
        with self.assertRaisesRegex(G.Bad, 'archived sha1'): G.stock_from(bytes(bad))
        bad = bytearray(pkg); bad[len(pkg) - len(payload) - 20] ^= 1                    # the TOC's stored sha1
        with self.assertRaisesRegex(G.Bad, 'table of contents sha1'): G.stock_from(bytes(bad))
        with self.assertRaisesRegex(G.Bad, 'one Payload'): G.stock_from(xar(payload, 'Other.pkg'))
        with self.assertRaisesRegex(G.Bad, 'no file'): G.stock_from(gzip.compress(odc({'x': b'1' * 10})))
        with self.assertRaisesRegex(G.Bad, 'SHA-256'): G.stock_from(mutate(STOCK, 0x20000, b'\x00\x00'))


if __name__ == '__main__':
    print(f'stock image: {"stock/MPKminiIV_v1.41_stock.bin (real)" if REAL else "synthetic stand-in (no stock/ file)"}')
    unittest.main(verbosity=2)
