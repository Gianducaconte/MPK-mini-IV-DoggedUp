#!/usr/bin/env python3
"""Pack a DoggedUp app binary into a full 256 KiB MPK mini IV image accepted by Akai's updater/bootloader.

  0x00000-0x0BFFF  Akai bootloader + its staged copy, byte for byte from the stock v1.41 image
  0x0C000-0x29FFF  app (vector table at 0x0C000, at most 120 KiB; 0x2A000-0x3EFFF is the firmware's saved data)
  ..      0x3F7FF  0xFF, except 0x38FFE-0x38FFF = 00 00 (app valid: 0xFF there keeps the bootloader in update mode)
  0x3F800-0x3FFFF  last page from stock (the bootloader keeps the unit's own header and, when the layout byte
                   matches, its settings); version (BCD) at 0x3FFF6, BE sum16 of bytes 0x00000-0x3FFFD at 0x3FFFE

  python3 tools/mkimage.py                                 # firmware/build/doggedup.bin -> doggedup_full.bin
  python3 tools/mkimage.py APP.bin OUT.bin --version 00.02

This file also holds the flash map and the pins of Akai's image that the other tools use.
Protocol and flash map: open-mpk4 docs/hardware/update-protocol.md (static analysis of stock v1.41, MIT).
"""
import argparse, hashlib, os, re, struct, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
STOCK = os.path.join(ROOT, 'stock', 'MPKminiIV_v1.41_stock.bin')
STOCK_SHA256 = 'd196bc38d1f55b53c6ecc49c2401db0f94fc682b3317aa4f0af501c9c9db4c19'   # Akai v1.41, whole 256 KiB
BOOT_SHA256 = 'b35c71e617d8248d9cee69de22bb3646581821760a91a254ba1106029de8e0d6'   # stock[0x0000:0x6000]

FLASH, SIZE, PKT = 0x08000000, 0x40000, 16
BOOT, STAGE_END = 0x6000, 0xC000          # bootloader 0x0000-0x5FFF, staged copy 0x6000-0xBFFF
APP_OFF, APP_MAX = 0xC000, 0x1E000        # app region 0x0C000-0x29FFF (firmware/src/flash.h: data from 0x2A000)
APP_VALID = 0x38FFE                       # 2 bytes; 0xFF in either = the bootloader stays in update mode
SETTINGS_BACKUP = 0x3F000                 # 0x3F000-0x3F7FF: the stock app's settings backup, never written by an update
LAST_PAGE = 0x3F800                       # 0x3F800-0x3F82B: the unit's serials + wheel calibration, always kept
HEADER_END = 0x3F82C
VIDPID, LAYOUT, VERSION, CHECKSUM = 0x3FFF0, 0x3FFF5, 0x3FFF6, 0x3FFFE
TRAILER = bytes([0x09, 0xE8, 0x00, 0x5D, 0xFF])   # VID 09E8, PID 005D, FF
SRAM = (0x20000000, 0x20018000)           # 96 KiB


def sum16(b): return sum(b) & 0xFFFF
def checksum(img): return sum16(img[:CHECKSUM])
def stored_checksum(img): return struct.unpack_from('>H', img, CHECKSUM)[0]
def version_str(img): return f'{img[VERSION]:02X}.{img[VERSION + 1]:02X}'
def rel(path): r = os.path.relpath(path); return os.path.abspath(path) if r.startswith('..') else r


def read(path):
    with open(path, 'rb') as f: return f.read()


def write(path, data):
    with open(path, 'wb') as f: f.write(data)


def load_stock(path=None):
    """Akai's v1.41 image, checked against its pinned SHA-256 (the tools never use an unverified one)."""
    path = path or STOCK
    if not os.path.exists(path):
        sys.exit(f"missing {rel(path)}\nRun first:  python3 tools/get_stock_firmware.py   (gets Akai's official v1.41 image)")
    stock = read(path)
    if hashlib.sha256(stock).hexdigest() != STOCK_SHA256:
        sys.exit(f"{rel(path)} is not Akai's v1.41 image (SHA-256 mismatch) - refusing to use it")
    return stock


def vector_error(img, off, lo, hi):
    """Why the vector table at `off` is not a plausible app for the bootloader to jump into (None = fine).
    The reset vector must be a Thumb address inside [lo, hi) (image offsets)."""
    sp, rv = struct.unpack_from('<II', img, off)
    if not (SRAM[0] < sp <= SRAM[1] and sp % 4 == 0): return f'initial SP {sp:#010x} is not a word-aligned SRAM address in (0x20000000, 0x20018000]'
    if not (rv & 1 and FLASH + lo <= rv - 1 < FLASH + hi): return f'reset vector {rv:#010x} is not a Thumb address inside the app'
    return None


def parse_version(s):
    """'00.01' -> (0x00, 0x01): BCD major.minor as the updater shows it; never 0xFF."""
    if not re.fullmatch(r'\d\d\.\d\d', s): sys.exit(f'version must look like 00.01 (two BCD digits each), got {s!r}')
    return tuple(int(x, 16) for x in s.split('.'))


def build(stock, app, version=(0x00, 0x01)):
    if len(stock) != SIZE or hashlib.sha256(stock).hexdigest() != STOCK_SHA256:
        sys.exit("stock image is not Akai's v1.41 file (SHA-256 mismatch)")
    if checksum(stock) != stored_checksum(stock):
        sys.exit('stock image: the checksum rule (BE sum16 of 0x00000-0x3FFFD) does not reproduce its stored value - stop')
    if not 8 <= len(app) <= APP_MAX: sys.exit(f'app is {len(app)} bytes, must be 8..{APP_MAX} (0x0C000-0x29FFF)')
    err = vector_error(app + bytes(8), 0, APP_OFF, APP_OFF + len(app))
    if err: sys.exit(f'app vector table looks wrong: {err}')
    if len(version) != 2 or any(b > 0x99 or b & 0x0F > 9 for b in version): sys.exit('version must be BCD, e.g. 00.01')
    img = bytearray(b'\xff' * SIZE)
    img[:STAGE_END] = stock[:STAGE_END]                  # Akai bootloader + staged copy, untouched
    img[APP_OFF:APP_OFF + len(app)] = app
    img[APP_VALID:APP_VALID + 2] = b'\x00\x00'           # app valid: the bootloader starts the app
    img[LAST_PAGE:] = stock[LAST_PAGE:]                  # settings page + trailer (VID/PID, layout byte) from stock
    img[VERSION:VERSION + 2] = bytes(version)
    img[CHECKSUM:] = struct.pack('>H', checksum(img))
    # Safety. The bootloader never writes 0x0000-0x5FFF, but it rewrites the staged copy 0x6000-0xBFFF, and the stock
    # app copies that over the bootloader when the marker bytes 0x5FFF/0xBFFF differ (brick if it is not genuine).
    # 0xFF at 0x38FFE/F keeps the unit in update mode; 0xFF version bytes make the C4 readback meaningless.
    checks = [(img[:BOOT] == img[BOOT:STAGE_END] == stock[:BOOT], '0x0000-0xBFFF must be the stock bootloader twice'),
              (hashlib.sha256(img[:BOOT]).hexdigest() == BOOT_SHA256, 'unexpected bootloader hash'),
              (img[APP_VALID:APP_VALID + 2] == b'\x00\x00', 'app-valid bytes must be 00 00'),
              (0xFF not in img[VERSION:VERSION + 2], 'version bytes must not be 0xFF'),
              (img[VIDPID:VIDPID + 5] == TRAILER and img[LAYOUT] == stock[LAYOUT], 'trailer must be stock'),
              (stored_checksum(img) == checksum(img), 'checksum')]
    for ok, what in checks:
        if not ok: sys.exit(f'internal error, image not written: {what}')
    return bytes(img)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('app', nargs='?', default=os.path.join(ROOT, 'firmware', 'build', 'doggedup.bin'))
    ap.add_argument('out', nargs='?', default=os.path.join(ROOT, 'firmware', 'build', 'doggedup_full.bin'))
    ap.add_argument('--stock', default=STOCK, help="Akai's official image (get it with: python3 tools/get_stock_firmware.py)")
    ap.add_argument('--version', default='00.01', help='BCD major.minor shown by the bootloader, e.g. 00.01')
    a = ap.parse_args()
    version = parse_version(a.version)
    if not os.path.exists(a.app): sys.exit(f'missing {rel(a.app)} (build the firmware first: cd firmware && make)')
    app = read(a.app)
    img = build(load_stock(a.stock), app, version)
    write(a.out, img)
    print(f'{rel(a.out)}: app {len(app)} bytes ({100 * len(app) // APP_MAX}% of {APP_MAX // 1024} KiB), version {version_str(img)}, '
          f'checksum {stored_checksum(img):#06x}, sha256 {hashlib.sha256(img).hexdigest()[:16]}')
    print(f'  0x00000-0x0BFFF = stock bootloader x2, app-valid 00 00 at {APP_VALID:#07x}, '
          f'last page from stock (layout {img[LAYOUT]:02X})')
