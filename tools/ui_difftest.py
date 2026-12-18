#!/usr/bin/env python3
"""Compares EvoX's screens, original against rebuilt: boots each XBE in xemu
and plays the same gamepad script (tools/xemu_boot.py --ui), then puts each
pair of screenshots side by side with how much of the picture differs.

  python -I tools/ui_difftest.py [SCRIPT] [--original XBE] [--rebuilt XBE] [--out DIR]

SCRIPT defaults to tools/ui/menus.txt. Writes DIR/original/*.png,
DIR/rebuilt/*.png and DIR/side/*.png (original left, rebuilt right, the
differing pixels in red below), and prints the share of differing pixels per
screenshot. Animations (the logo, fades) differ with timing, so this is for
looking at, not a pass/fail test.
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from xemu_boot import write_png  # noqa: E402

INI = '[Misc]\r\nAutoLaunchGames = No\r\n'


def read_png(path):
    """Reads the PNGs write_png writes (8-bit RGB, one IDAT, filter 0)."""
    d = open(path, 'rb').read()
    pos, idat, width, height = 8, b'', 0, 0
    while pos < len(d):
        length, kind = struct.unpack('>I4s', d[pos:pos + 8])
        body = d[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height = struct.unpack('>II', body[:8])
        elif kind == b'IDAT':
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 3 + 1
    return width, height, [raw[y * stride + 1:(y + 1) * stride] for y in range(height)]


def side_by_side(a, b, out):
    w, h, rows_a = a
    _, _, rows_b = b
    differing = 0
    rows = []
    diff_rows = []
    for y in range(h):
        ra, rb = rows_a[y], rows_b[y]
        rows.append(ra + rb)
        line = bytearray(w * 3 * 2)
        for x in range(w):
            pa, pb = ra[x * 3:x * 3 + 3], rb[x * 3:x * 3 + 3]
            if max(abs(pa[i] - pb[i]) for i in range(3)) > 24:
                differing += 1
                line[x * 3:x * 3 + 3] = b'\xff\x00\x00'
                line[(w + x) * 3:(w + x) * 3 + 3] = b'\xff\x00\x00'
            else:
                grey = sum(pa) // 6
                line[x * 3:x * 3 + 3] = bytes((grey,) * 3)
                line[(w + x) * 3:(w + x) * 3 + 3] = bytes((grey,) * 3)
        diff_rows.append(bytes(line))
    write_png(out, w * 2, h * 2, rows + diff_rows)
    return differing / float(w * h)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('script', nargs='?', default=os.path.join(ROOT, 'tools', 'ui', 'menus.txt'))
    ap.add_argument('--original', default=os.path.join(ROOT, 'original', 'evoxdash.xbe'))
    ap.add_argument('--rebuilt', default=os.path.join(ROOT, 'build', 'vs-rxdk', 'Release', 'evoxdash.xbe'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'uidiff'))
    ap.add_argument('--boot', type=float, default=35)
    ap.add_argument('--ini', help='the evox.ini to use (default: the default menu, no auto-launch)')
    ap.add_argument('--no-link', action='store_true',
                    help="boot with no network cable (xemu_boot.py --no-link); the script's 'cable' plugs it in")
    ap.add_argument('--only', choices=('original', 'rebuilt'), help='run just one (and compare with the last of the other)')
    args = ap.parse_args()

    work = tempfile.mkdtemp(prefix='evoxui_')
    try:
        ini = args.ini
        if ini is None:
            ini = os.path.join(work, 'evox.ini')
            with open(ini, 'w', newline='') as f:
                f.write(INI)
        for name, xbe in (('original', args.original), ('rebuilt', args.rebuilt)):
            if args.only and args.only != name:
                continue
            folder = os.path.join(work, name)
            os.makedirs(folder)
            copy = os.path.join(folder, 'evoxdash.xbe')
            shutil.copy(xbe, copy)
            exe = os.path.splitext(xbe)[0] + '.exe'
            if os.path.exists(exe):
                shutil.copy(exe, os.path.splitext(copy)[0] + '.exe')
            out = os.path.join(args.out, name)
            shutil.rmtree(out, ignore_errors=True)
            print('booting', name, flush=True)
            code = subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'xemu_boot.py'), '--xbe', copy,
                                   '--ini', ini, '--boot', str(args.boot), '--ui', args.script,
                                   '--ui-out', out] + (['--no-link'] if args.no_link else [])).returncode
            if code != 0:
                print('%s: xemu_boot exit %d' % (name, code))
    finally:
        shutil.rmtree(work, ignore_errors=True)

    for name in ('original', 'rebuilt'):
        if not os.path.isdir(os.path.join(args.out, name)):
            print('no screenshots from the %s' % name)
            return 1
    side = os.path.join(args.out, 'side')
    os.makedirs(side, exist_ok=True)
    names = sorted(os.listdir(os.path.join(args.out, 'original')))
    for png in names:
        other = os.path.join(args.out, 'rebuilt', png)
        if not os.path.exists(other):
            print('%-32s only the original has it' % png)
            continue
        share = side_by_side(read_png(os.path.join(args.out, 'original', png)), read_png(other),
                             os.path.join(side, png))
        print('%-32s %5.1f%% of the pixels differ' % (png, share * 100))
    return 0


if __name__ == '__main__':
    sys.exit(main())
