#!/usr/bin/env python3
"""Print what's at addresses in the unpacked XBE: a C string, a wide string,
or (for .bss) that it's uninitialized.

  python -I tools/strings_at.py build/evoxdash.unpacked.xbe 0x80938 0x80850 ...
  python -I tools/strings_at.py build/evoxdash.unpacked.xbe --refs 0x1F610

--refs FUNC: every address above 0x7D5C0 that FUNC's code uses, with its
contents (needs build/export/functions.tsv for the function's size).
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sections(d):
    base = struct.unpack_from('<I', d, 0x104)[0]
    count, headers = struct.unpack_from('<II', d, 0x11C)
    for i in range(count):
        o = headers - base + i * 0x38
        _, va, vsize, raw, rsize = struct.unpack_from('<IIIII', d, o)
        yield va, vsize, raw, rsize


def describe(d, va):
    for sva, vsize, raw, rsize in sections(d):
        if not sva <= va < sva + vsize:
            continue
        off = va - sva
        if off >= rsize:
            return '(bss)'
        b = d[raw + off:raw + min(off + 0x80, rsize)]
        # Wide string if it looks like UTF-16 ASCII.
        if len(b) >= 4 and b[1] == 0 and 0x20 <= b[0] < 0x7F:
            end = 0
            while end + 1 < len(b) and (b[end] or b[end + 1]):
                end += 2
            return 'L' + repr(b[:end].decode('utf-16le', 'replace'))
        if b and 0x20 <= b[0] < 0x7F or b[:1] in (b'\t', b'\n', b'%'):
            end = b.find(b'\0')
            return repr(b[:end if end >= 0 else len(b)].decode('latin-1'))
        return 'dword %08x' % struct.unpack_from('<I', b.ljust(4, b'\0'))[0]
    return '(not in the image)'


def refs(d, func):
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    size = None
    for line in open(os.path.join(ROOT, 'build', 'export', 'functions.tsv')):
        parts = line.split('\t')
        if parts[0] == '%08x' % func:
            size = int(parts[1])
    if size is None:
        sys.exit('no function at %#x' % func)
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    raw = func - 0x11000 + 0x1000
    seen = []
    for ins in md.disasm(d[raw:raw + size], func):
        for m in re.findall(r'0x[0-9a-f]{5,6}\b', ins.op_str):
            a = int(m, 16)
            if a >= 0x7D5C0 and a not in seen:
                seen.append(a)
    return seen


def main():
    sys.stdout.reconfigure(errors='backslashreplace')
    d = open(sys.argv[1], 'rb').read()
    if sys.argv[2] == '--refs':
        addrs = refs(d, int(sys.argv[3], 16))
    else:
        addrs = [int(a, 16) for a in sys.argv[2:]]
    for a in addrs:
        print('%08x %s' % (a, describe(d, a)))


if __name__ == '__main__':
    main()
