#!/usr/bin/env python3
"""Fetch Akai's official MPK mini IV firmware v1.41 out of Akai's public installer and keep the device image.

The image is Akai's copyrighted code, so it is not part of this repository. It is needed to
  - build DoggedUp images (mkimage copies Akai's bootloader, its staged copy and the settings page), and
  - go back to the stock firmware at any time (python3 tools/mpk_flash.py flash stock --write).

Akai ships it inside the free Studio Instrument Collection installer, an ~8 GB macOS .pkg (a xar archive). This tool
reads only the archive's table of contents and its ~80 KB firmware member with HTTP range requests, checks the sha1s
the archive carries for both, unpacks the gzip cpio inside and keeps the one file whose SHA-256 is the pinned image.

  python3 tools/get_stock_firmware.py                    # range-reads a few hundred KB from Akai's server
  python3 tools/get_stock_firmware.py --from-file FILE   # the installer .pkg, its Payload (gzip cpio), a cpio or the .bin

Result: stock/MPKminiIV_v1.41_stock.bin (256 KiB, checked against its known SHA-256).
"""
# approach from open-mpk4 by giusmarci (MIT)
import argparse, gzip, hashlib, os, ssl, struct, subprocess, sys, tempfile, urllib.error, urllib.request, zlib
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkimage as M  # noqa: E402  (the pinned SHA-256 and the stock path live there)

INSTALLER_URL = ('https://cdn.inmusicbrands.com/Software/SIC/'
                 'Studio%20Instrument%20Collection%201.2.0.9-release%20Installer.pkg')
MEMBER = 'FirmwareContent.pkg'            # installer component holding the firmware; its Payload is a gzip cpio
XAR_HEADER = struct.Struct('>4sHHQQI')    # magic, header size, version, TOC length compressed/uncompressed, cksum alg
MAX_TOC, MAX_MEMBER = 16 << 20, 64 << 20  # refuse anything far larger than the real pieces (~150 KB, ~80 KB)
UA = 'doggedup-get-stock'


class Bad(Exception): pass


def http_reader(url):
    """read(offset, length) over HTTPS range requests. Python from python.org has no root certificates until its
    'Install Certificates' step is run; then the same request goes through the system's curl. The bytes are checked
    afterwards (archive sha1s + pinned SHA-256), so the transport is not what is trusted."""
    curl = []

    def via_urllib(off, n):
        req = urllib.request.Request(url, headers={'Range': f'bytes={off}-{off + n - 1}', 'User-Agent': UA})
        with urllib.request.urlopen(req, timeout=60) as r:
            if r.status != 206: raise Bad(f'the server ignored the range request (HTTP {r.status})')
            return r.read(n + 1)

    def via_curl(off, n):
        try:
            p = subprocess.run(['curl', '-fsSL', '--max-time', '60', '--max-filesize', str(n + 4096), '-A', UA,
                                '-r', f'{off}-{off + n - 1}', url], capture_output=True)
        except FileNotFoundError:
            raise Bad('this Python has no root certificates and curl is missing: run "Install Certificates.command" '
                      'in the Python folder')
        if p.returncode: raise Bad('curl failed: ' + p.stderr.decode(errors='replace').strip())
        return p.stdout

    def read(off, n):
        data = None
        if not curl:
            try: data = via_urllib(off, n)
            except urllib.error.URLError as e:
                if not isinstance(e.reason, ssl.SSLCertVerificationError): raise
                print("  (this Python has no root certificates: using the system's curl)")
                curl.append(1)
        if curl: data = via_curl(off, n)
        if len(data) != n: raise Bad(f'asked for {n} bytes at {off}, got {len(data)}')
        return data
    return read


def bytes_reader(blob):
    def read(off, n):
        if off + n > len(blob): raise Bad('the installer file is truncated')
        return blob[off:off + n]
    return read


def inflate(data, limit, what):
    d = zlib.decompressobj(47 if data[:2] == b'\x1f\x8b' else 15)    # 47: gzip header, 15: zlib
    out = d.decompress(data, limit + 1)
    if len(out) > limit or d.unconsumed_tail: raise Bad(f'{what} unpacks to more than {limit} bytes')
    if not d.eof: raise Bad(f'{what} is truncated')
    return out


def xar_member(read, suffix=MEMBER, name='Payload'):
    """Bytes of `name` in the xar directory whose name ends with `suffix`; the TOC sha1 and the member's archived
    and extracted sha1 are checked."""
    magic, hsize, _, toc_c, toc_u, ck = XAR_HEADER.unpack(read(0, XAR_HEADER.size))
    if magic != b'xar!': raise Bad('not a xar archive (macOS .pkg installer)')
    if not (0 < toc_c <= MAX_TOC and 0 < toc_u <= MAX_TOC): raise Bad('xar table of contents size is implausible')
    toc_z = read(hsize, toc_c)
    try: toc = ET.fromstring(inflate(toc_z, MAX_TOC, 'table of contents'))
    except (zlib.error, ET.ParseError) as e: raise Bad(f'xar table of contents unreadable: {e}')
    heap = hsize + toc_c
    c = toc.find('toc/checksum')
    if ck != 1 or c is None or c.get('style') != 'sha1': raise Bad('xar table of contents is not sha1-checksummed')
    if read(heap + int(c.findtext('offset')), int(c.findtext('size'))) != hashlib.sha1(toc_z).digest():
        raise Bad('xar table of contents sha1 mismatch')
    dirs = [d for d in toc.iter('file') if d.findtext('type') == 'directory' and (d.findtext('name') or '').endswith(suffix)]
    hits = [f for d in dirs for f in d.findall('file') if f.findtext('name') == name and f.find('data') is not None]
    if len(hits) != 1: raise Bad(f'expected one {name} in a *{suffix} component, found {len(hits)}')
    data = hits[0].find('data')
    off, length, size = (int(data.findtext(k)) for k in ('offset', 'length', 'size'))
    if not (0 < length <= MAX_MEMBER and 0 < size <= MAX_MEMBER): raise Bad(f'{name} size is implausible')
    sums = {k: data.find(k) for k in ('archived-checksum', 'extracted-checksum')}
    if any(e is None or e.get('style') != 'sha1' for e in sums.values()): raise Bad(f'{name}: no sha1 checksums in the TOC')
    raw = read(heap + off, length)
    if hashlib.sha1(raw).hexdigest() != sums['archived-checksum'].text.strip(): raise Bad(f'{name}: archived sha1 mismatch')
    enc = data.find('encoding')
    enc = enc.get('style') if enc is not None else 'application/octet-stream'
    if enc == 'application/x-gzip': out = inflate(raw, MAX_MEMBER, name)
    elif enc == 'application/octet-stream': out = raw
    else: raise Bad(f'{name}: encoding {enc} not supported')
    if hashlib.sha1(out).hexdigest() != sums['extracted-checksum'].text.strip(): raise Bad(f'{name}: extracted sha1 mismatch')
    return out


def cpio_files(blob):
    """{name: bytes} of the regular files in an odc (070707) or newc (070701/2) cpio archive."""
    files, o = {}, 0
    while o < len(blob):
        if blob[o:o + 6] == b'070707':
            h = blob[o:o + 76]
            mode, namesize, size, at, pad = int(h[18:24], 8), int(h[59:65], 8), int(h[65:76], 8), o + 76, lambda n: n
        elif blob[o:o + 6] in (b'070701', b'070702'):
            h = blob[o:o + 110]
            mode, size, namesize, at, pad = int(h[14:22], 16), int(h[54:62], 16), int(h[94:102], 16), o + 110, lambda n: (n + 3) & ~3
        else: raise Bad(f'not a cpio archive (bad header at {o})')
        name, data_at = blob[at:at + namesize - 1].decode('utf8', 'replace'), pad(at + namesize)
        if name == 'TRAILER!!!': break
        if data_at + size > len(blob): raise Bad('cpio archive truncated')
        if mode & 0o170000 == 0o100000: files[name] = blob[data_at:data_at + size]
        o = pad(data_at + size)
    return files


def stock_from(blob, depth=0):
    """The verified stock image inside `blob`: installer .pkg, gzip, cpio or the image itself."""
    if depth > 4: raise Bad('nested too deep')
    if blob[:4] == b'xar!': return stock_from(xar_member(bytes_reader(blob)), depth + 1)
    if blob[:2] == b'\x1f\x8b': return stock_from(inflate(blob, MAX_MEMBER, 'gzip data'), depth + 1)
    if blob[:5] == b'07070':
        found = [d for d in cpio_files(blob).values() if hashlib.sha256(d).hexdigest() == M.STOCK_SHA256]
        if not found: raise Bad('no file in the archive is the pinned v1.41 image')
        blob = found[0]
    if len(blob) != M.SIZE or hashlib.sha256(blob).hexdigest() != M.STOCK_SHA256:
        raise Bad("not Akai's v1.41 image (SHA-256 mismatch)")
    return blob


def store(img, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), prefix='.stock-')
    with os.fdopen(fd, 'wb') as f: f.write(img)
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--from-file', metavar='FILE', help='installer .pkg, its Payload (gzip cpio), a cpio, or the .bin')
    ap.add_argument('--url', default=INSTALLER_URL, help="the installer to range-read (default: Akai's)")
    a = ap.parse_args()
    out = M.STOCK
    if os.path.exists(out) and hashlib.sha256(M.read(out)).hexdigest() == M.STOCK_SHA256:
        print('already there:', M.rel(out)); return
    try:
        if a.from_file:
            img = stock_from(M.read(a.from_file))
        else:
            print('reading the firmware member of Akai\'s Studio Instrument Collection installer (range requests):')
            print(' ', a.url)
            img = stock_from(xar_member(http_reader(a.url)))
    except (Bad, OSError, ValueError, EOFError) as e:
        sys.exit(f'FAILED: {e}')
    store(img, out)
    print(f'saved {M.rel(out)} ({len(img)} bytes, v{M.version_str(img)}, SHA-256 {hashlib.sha256(img).hexdigest()} verified)')


if __name__ == '__main__':
    main()
