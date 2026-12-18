#!/usr/bin/env python3
"""Find the in-game modules' library functions: the modules link the same
XDK libraries (the C runtime, XAPI, XNet) as the dashboard, so a module
function whose code is the same as one of the dashboard's, apart from
addresses, is that library function.

  python -I tools/ell_libmatch.py build/ell/normal.exe [--all]

Needs build/ida/evoxdash.unpacked.xbe and build/export/functions.tsv (IDA
export), and the image's .functions.tsv (tools/ida_scripts/ell_load.py).
Writes <image>.libmatch.tsv: module address, size, XBE address, section,
name (from symbols/xdk.txt and build/export/names.tsv, when known).
"""
import os
import struct
import sys

import capstone

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from xbe import Xbe  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def masked(code, base, relocs, md):
    """The bytes, with branch displacements and relocated DWORDs (or, with no
    relocations known, any DWORD operand that looks like an address) zeroed."""
    out = bytearray(code)
    for insn in md.disasm(bytes(code), base):
        off = insn.address - base
        size = insn.size
        b = insn.bytes
        if b[0] in (0xE8, 0xE9) and size == 5:
            out[off + 1:off + 5] = b'\0\0\0\0'
            continue
        if b[0] == 0x0F and 0x80 <= b[1] <= 0x8F and size == 6:
            out[off + 2:off + 6] = b'\0\0\0\0'
            continue
        if relocs is None:
            # Operands of 4 bytes that point into an image (XBE: 0x10000 up).
            for i in range(1, size - 3):
                v = struct.unpack_from('<I', b, i)[0]
                if 0x10000 <= v < 0x01000000:
                    out[off + i:off + i + 4] = b'\0\0\0\0'
    if relocs is not None:
        for r in relocs:
            if base <= r < base + len(code) - 3:
                o = r - base
                out[o:o + 4] = b'\0\0\0\0'
    return bytes(out)


def read_names():
    names = {}
    path = os.path.join(ROOT, 'symbols', 'xdk.txt')
    for line in open(path):
        if line.startswith('#'):
            continue
        parts = line.split()
        if len(parts) >= 2:
            names[int(parts[0], 16)] = parts[1]
    # IDA's names (tools/ida_scripts/names.py), FLIRT's among them.
    path = os.path.join(ROOT, 'build', 'export', 'names.tsv')
    for line in open(path):
        addr, name = line.split()[:2]
        if not name.startswith(('unknown_libname', 'StartAddress')):
            names.setdefault(int(addr, 16), name)
    return names


def main():
    image_path = sys.argv[1]
    image = open(image_path, 'rb').read()[0x200:]   # past the PE headers
    info = {}
    relocs = set()
    for line in open(image_path + '.txt'):
        k, v = line.split()[:2]
        if k == 'reloc':
            relocs.add(int(v, 16))
        else:
            info[k] = int(v, 16)
    base = info['base']
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)

    xbe = Xbe(os.path.join(ROOT, 'build', 'ida', 'evoxdash.unpacked.xbe'))
    flat_base, flat = xbe.base, xbe.flat_image()
    by_size = {}
    for line in open(os.path.join(ROOT, 'build', 'export', 'functions.tsv')).read().splitlines()[1:]:
        addr, size, section = line.split('\t')[:3]
        a, s = int(addr, 16), int(size)
        if section == '.text' and a < 0x26700:
            continue    # EvoX's own code
        if 0x95D68 <= a < 0xCE9E8:
            continue    # the modules themselves, in .data
        by_size.setdefault(s, []).append((a, section))
    cache = {}
    names = read_names()

    funcs = []
    for line in open(image_path + '.functions.tsv').read().splitlines()[1:]:
        addr, size, _ = line.split('\t')
        funcs.append((int(addr, 16), int(size)))
    out = []
    matched = 0
    for a, s in funcs:
        mine = masked(image[a - base:a - base + s], a, relocs, md)
        hit = None
        for xa, section in by_size.get(s, []):
            if xa not in cache:
                o = xa - flat_base
                cache[xa] = masked(flat[o:o + s], xa, None, md)
            theirs = cache[xa]
            # Compare with the union of both masks.
            if all(m == t or m == 0 or t == 0 for m, t in zip(mine, theirs)) and \
                    sum(1 for m, t in zip(mine, theirs) if m == t and m != 0) >= s * 3 // 4:
                hit = (xa, section)
                break
        if hit:
            matched += 1
            out.append('%08x\t%d\t%08x\t%s\t%s' % (a, s, hit[0], hit[1], names.get(hit[0], '')))
        elif '--all' in sys.argv:
            out.append('%08x\t%d\t\t\t' % (a, s))
    with open(image_path + '.libmatch.tsv', 'w') as f:
        f.write('module\tsize\txbe\tsection\tname\n')
        f.write('\n'.join(out) + '\n')
    total = sum(s for _, s in funcs)
    lib = sum(int(l.split('\t')[1]) for l in out if l.split('\t')[2])
    print('%s: %d of %d functions match the XBE (%d of %d bytes)' % (image_path, matched, len(funcs), lib, total))


if __name__ == '__main__':
    main()
