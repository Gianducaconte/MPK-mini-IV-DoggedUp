#!/usr/bin/env python3
"""DoggedUp flasher for the Akai MPK mini IV (AT32F405, USB 09E8:005D) via Akai's HID bootloader.

  python3 tools/mpk_flash.py probe                  # ask the device which mode it is in (safe)
  python3 tools/mpk_flash.py update-mode            # SysEx F0 47 00 5D 74 00 00 F7: restart into update mode
  python3 tools/mpk_flash.py flash IMAGE.bin        # dry run: validate the image, print the plan, open no device
  python3 tools/mpk_flash.py flash IMAGE.bin --write
  python3 tools/mpk_flash.py flash stock --write    # the way back: Akai's v1.41 from stock/

Update mode: unplug, hold SHIFT + UNDO, plug USB in (the screen shows "Upgrade"), or run update-mode.
Protocol (open-mpk4 docs/hardware/update-protocol.md): C1 erases 0x06000-0x3EFFF; C2 writes 16 bytes, ignored below
0x6000 and in 0x3F000-0x3F7FF; 0x3F800-0x3FFFF is staged in RAM and committed by the packet at 0x3FFF0, keeping the
unit's serials and wheel calibration (and its settings if the layout byte matches); C3 starts the app. Packets go in
the order Akai's updater sends them: every 16 bytes from 0x00000 to 0x3FFF0, ascending, stop-and-wait.
Images are refused unless 0x0000-0xBFFF equals Akai's file (the stock app copies 0x6000-0xBFFF over the bootloader).
"""
import argparse, glob, hashlib, os, struct, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkimage as M  # noqa: E402  (flash map + pins of Akai's image)

VID, PID, USAGE_PAGE = 0x09E8, 0x005D, 0xFFA0
SYSEX_UPDATE_MODE = bytes([0xF0, 0x47, 0x00, 0x5D, 0x74, 0x00, 0x00, 0xF7])
ERASE_TIMEOUT_MS, TIMEOUT_MS = 30000, 2000
RECOVER = ("Akai's bootloader is still there (an update never writes 0x0000-0x5FFF), so a retry is safe:\n"
           "unplug the MPK, hold SHIFT + UNDO while plugging it back in (the screen shows the update mode),\n"
           "then run the same command again.")


def cmd(c): return bytes([0x55, 0x4F, c]) + bytes(29)


def c2(off, data):
    """55 4F C2, BE offset, 00, (offset >> 4) & 0x3F as Akai's updater sets them (the device ignores both),
    16 data bytes, 5 x 00, BE sum16 of the data."""
    p = bytearray(32); p[0:3] = b'\x55\x4F\xC2'
    p[3:7] = struct.pack('>I', off); p[8] = (off >> 4) & 0x3F
    p[9:25] = data; p[30:32] = struct.pack('>H', M.sum16(data))
    return bytes(p)


def packets(img):
    """(offset, packet) for every 16 bytes from 0x00000 to 0x3FFF0 ascending, as Akai's updater sends them.
    0x3FFF0 comes last: it commits the staged last page, which needs all 128 packets of 0x3F800-0x3FFE0 before it."""
    return [(o, c2(o, img[o:o + M.PKT])) for o in range(0, M.SIZE, M.PKT)]


def problems(img, stock):
    """Reasons to refuse `img` ([] = safe to flash); `stock` is the verified v1.41 image, which passes all of them."""
    if len(img) != M.SIZE: return [f'image is {len(img)} bytes, must be exactly 256 KiB']
    e = []
    if img[:M.STAGE_END] != stock[:M.STAGE_END]:
        e.append("0x0000-0xBFFF differs from Akai's bootloader + staged copy (the stock app copies 0x6000-0xBFFF "
                 "over the bootloader: brick risk)")
    if img[M.APP_VALID:M.APP_VALID + 2] != b'\x00\x00':     # Akai's file carries 00 00 there too
        e.append('app-valid bytes 0x38FFE-0x38FFF are not 00 00')
    if 0xFF in img[M.VERSION:M.VERSION + 2]: e.append('version bytes 0x3FFF6-0x3FFF7 contain 0xFF')
    if img[M.VIDPID:M.VIDPID + 5] != M.TRAILER: e.append(f'trailer is {img[M.VIDPID:M.VIDPID + 5].hex()}, not 09e8005dff')
    if img[M.LAYOUT] != stock[M.LAYOUT]:
        e.append(f'layout byte {img[M.LAYOUT]:#04x} != stock {stock[M.LAYOUT]:#04x} (the unit\'s settings would be replaced)')
    if M.stored_checksum(img) != M.checksum(img): e.append('checksum at 0x3FFFE does not match (BE sum16 of 0x00000-0x3FFFD)')
    err = M.vector_error(img, M.APP_OFF, M.APP_OFF, M.APP_VALID)
    if err: e.append(f'app vector table at 0x0C000: {err}')
    return e


def validate(img, stock):
    e = problems(img, stock)
    if e: sys.exit('REFUSED:\n  ' + '\n  '.join(e))
    return img


def show_plan(img, stock, path):
    pk = packets(img)
    kind = "Akai's stock v1.41 (the way back)" if img == stock else 'DoggedUp image'
    print(f'image OK: {M.rel(path)}  {kind}, version {M.version_str(img)}, sha256 {hashlib.sha256(img).hexdigest()[:16]}')
    print(f'plan (stop-and-wait over HID {VID:04X}:{PID:04X}, page {USAGE_PAGE:#06x}, 32-byte reports):')
    print(f'  C4 must answer F4 (bootloader), then C1 erases 0x06000-0x3EFFF (F1 within {ERASE_TIMEOUT_MS // 1000} s)')
    print(f'  {len(pk)} x C2, 16 bytes each, 0x00000-0x3FFF0 ascending, each must answer F2 within {TIMEOUT_MS // 1000} s:')
    rows = [(0, M.BOOT, 'acked, not written: the bootloader never writes itself'),
            (M.BOOT, M.SETTINGS_BACKUP, 'programmed: staged bootloader copy, app, app-valid '
                                         f'{img[M.APP_VALID:M.APP_VALID + 2].hex(" ")} at 0x38FFE'),
            (M.SETTINGS_BACKUP, M.LAST_PAGE, 'acked, not written (the stock settings backup page)'),
            (M.LAST_PAGE, M.SIZE, 'staged in RAM, committed by the last packet 0x3FFF0: the unit keeps 0x3F800-0x3F82B')]
    for lo, hi, what in rows: print(f'    {lo:#07x}-{hi - 1:#07x} {(hi - lo) // M.PKT:5d} packets  {what}')
    print(f'                                      (serials, wheel calibration) and, if its layout byte is also '
          f'{img[M.LAYOUT]:02X}, its settings')
    print(f'  first {pk[0][1].hex(" ")}')
    print(f'  last  {pk[-1][1].hex(" ")}')
    print(f'  C4 must read back v{M.version_str(img)}, then C3 (answer F3): the bootloader starts the new firmware')
    backups = sorted(glob.glob(os.path.join(M.ROOT, 'backup', 'programs-*.syx')))
    print('C1 erases programs 1-16 and the arp patterns (0x39000-0x3EFFF). ' +
          (f'Latest program backup: {M.rel(backups[-1])}' if backups else
           'No program backup yet: run python3 tools/mpk_backup.py with the stock firmware running.'))


# ------------------------------------------------------------------ device
class NoDevice(Exception): pass


class Dev:
    """Akai's HID interface (vendor page 0xFFA0): 32-byte reports, no report ID, one reply per request."""
    def __init__(self):
        import hid
        found = {d['path']: d for d in hid.enumerate(VID, PID)
                 if d.get('usage_page') == USAGE_PAGE or (not d.get('usage_page') and d.get('interface_number') == 0)}
        if not found: raise NoDevice('MPK mini IV HID interface not found (is it plugged in?)')
        if len(found) > 1: raise NoDevice('more than one MPK mini IV HID interface found: connect only the unit to flash')
        self.h = hid.device(); self.h.open_path(next(iter(found)))
        while self.h.read(64, timeout_ms=10): pass           # drop anything stale, once
    def xfer(self, pkt, timeout_ms=TIMEOUT_MS):
        assert len(pkt) == 32
        if self.h.write(b'\x00' + pkt) < 0: raise OSError('HID write failed')
        r = bytes(self.h.read(64, timeout_ms=timeout_ms))
        if not r: raise TimeoutError(f'no reply within {timeout_ms / 1000:g} s')
        if r[:2] != b'UI': raise OSError(f'unexpected reply {r.hex()}')
        return r
    def close(self): self.h.close()


def open_device():
    try: return Dev()
    except NoDevice as e: sys.exit(str(e))


def probe(d):
    r = d.xfer(cmd(0xC4))
    if r[2] == 0xF4: return 'bootloader', f'{r[3]:02X}.{r[4]:02X}'
    if r[2] == 0xE4: return 'app', None
    return 'unknown', r.hex()


def fail(msg): sys.exit(f'\n{msg}\n{RECOVER}')


def write(d, img, reopen=None):
    """C4 must say bootloader; then send_all(); then look at what comes back on USB."""
    try: mode, ver = probe(d)
    except OSError as e: sys.exit(f'no answer to C4 ({e}); nothing was written')
    if mode != 'bootloader':
        sys.exit('the MPK is running its firmware, not the bootloader. Enter update mode first:\n'
                 '  python3 tools/mpk_flash.py update-mode   (or hold SHIFT + UNDO while plugging it in)')
    print(f'bootloader ready (installed firmware v{ver})')
    try: ver, secs = send_all(d, img)
    except KeyboardInterrupt: fail('interrupted (Ctrl-C)')
    print(f'written, v{ver} read back from the bootloader, started in {secs:.1f}s')
    if reopen is None: return
    d.close()                                          # the app brings USB up again: look for it once more
    for _ in range(30):
        time.sleep(0.5)
        try: d = reopen(); break
        except (NoDevice, OSError): d = None
    if d is None:
        print('re-probe: no HID interface came back within 15 s (normal for a firmware without it); check the screen'); return
    try: mode, v = probe(d)
    except OSError as e: mode, v = f'no answer ({e})', None
    finally: d.close()
    print(f're-probe: {mode}' + (f' v{v}' if v else '') +
          (' - the new firmware is running' if mode == 'app' else ' - power-cycle the MPK and run probe again'))


def send_all(d, img):
    """C1 -> every C2 in order -> C4 readback -> C3; any error stops with the recovery advice."""
    t0 = time.time()
    print(f'erasing 0x06000-0x3EFFF (up to {ERASE_TIMEOUT_MS // 1000} s) ...', flush=True)
    try: r = d.xfer(cmd(0xC1), ERASE_TIMEOUT_MS)
    except OSError as e: fail(f'erase: {e}')
    if r[2] != 0xF1: fail(f'erase failed: reply {r.hex()}')
    print(f'erased in {time.time() - t0:.1f}s')
    plan = packets(img)
    for i, (off, p) in enumerate(plan):
        try: r = d.xfer(p)
        except OSError as e: fail(f'write stopped at {off:#07x}: {e}')
        if r[2] != 0xF2:
            fail(f'write refused at {off:#07x}: reply {r[:3].hex(" ")}' + (' (E2: bad checksum or address)' if r[2] == 0xE2 else ''))
        if i % 512 == 0 or i == len(plan) - 1:
            print(f'\r  writing {100 * (i + 1) // len(plan):3d}%  ({off:#07x})', end='', flush=True)
    print()
    want = M.version_str(img)
    try: mode, ver = probe(d)                          # the bootloader reads 0x3FFF6/7 from flash: page committed?
    except OSError as e: fail(f'version readback: {e}')
    if (mode, ver) != ('bootloader', want): fail(f'version readback: got {mode} {ver}, want {want}; not starting it')
    try: r = d.xfer(cmd(0xC3))
    except OSError as e: fail(f'finish (C3): {e}')
    if r[2] != 0xF3: fail(f'finish (C3) failed: reply {r.hex()}')
    return ver, time.time() - t0


def update_mode(port=None):
    import mido
    want = port or 'MPK mini IV'
    names = [n for n in mido.get_output_names() if want in n]
    if not names:
        sys.exit(f'no MIDI output whose name contains "{want}". Is the MPK running its firmware? '
                 '(In update mode it has no MIDI port: check with probe.)')
    with mido.open_output(names[0]) as o: o.send(mido.Message('sysex', data=SYSEX_UPDATE_MODE[1:-1]))
    print(f'sent {SYSEX_UPDATE_MODE.hex(" ").upper()} to "{names[0]}"' + (f' (also matching: {names[1:]})' if names[1:] else ''))
    print('the MPK restarts in update mode (screen: "Upgrade"). Check with: python3 tools/mpk_flash.py probe')


def flash(path, write_it):
    stock = M.load_stock()
    if path == 'stock': path = M.STOCK
    if not os.path.isfile(path): sys.exit(f'missing {path}')
    img = validate(M.read(path), stock)
    show_plan(img, stock, path)
    if not write_it: print('dry run only: no device was opened. Add --write to flash.'); return
    write(open_device(), img, reopen=Dev)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest='cmd', required=True)
    sp.add_parser('probe', help='which mode is the MPK in (C4)')
    u = sp.add_parser('update-mode', help='send SysEx 0x74: restart into the bootloader update mode')
    u.add_argument('--port', help='MIDI output name to look for (default "MPK mini IV")')
    f = sp.add_parser('flash', help='validate an image and (with --write) flash it')
    f.add_argument('image', help='256 KiB image, or "stock" for stock/MPKminiIV_v1.41_stock.bin')
    f.add_argument('--write', action='store_true', help='really flash (default: dry run, no device)')
    a = ap.parse_args()
    if a.cmd == 'probe':
        d = open_device()
        try: mode, ver = probe(d)
        except OSError as e: sys.exit(f'no answer to C4: {e}')
        finally: d.close()
        print({'bootloader': f'bootloader (update mode), installed firmware v{ver}',
               'app': 'app: the firmware is running (enter update mode with update-mode, or SHIFT + UNDO at plug-in)'}
              .get(mode, f'unknown reply {ver}'))
    elif a.cmd == 'update-mode':
        update_mode(a.port)
    else:
        flash(a.image, a.write)
