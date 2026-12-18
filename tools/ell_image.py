#!/usr/bin/env python3
"""Turn an in-game module (build/assets/ell_*.bin, as extract_assets.py writes
them, not encrypted) into an image loaded at a base address, with its
relocations applied, for IDA.

  python -I tools/ell_image.py build/assets/ell_normal.bin build/ell/normal.exe [base]

The image is wrapped in a minimal PE (one read/write/execute section at the
base) so IDA loads it as a flat 32-bit program. Also writes <image>.txt: the
base, the entry point, the import table and its kernel functions, and every
relocated offset (tools/ida_scripts/ell_load.py reads it).
"""
import os
import re
import struct
import sys

DEFAULT_BASE = 0x10000000
ORDINALS = 'C:/ProgramData/RXDK/sdk/include/xboxkrnl/xboxkrnl_ordinals.h'


def kernel_names():
    names = {}
    path = os.environ.get('RXDK_ORDINALS', ORDINALS)
    for m in re.finditer(r'#define RXDK_ORDINAL_(\w+) (\d+)', open(path).read()):
        names[int(m.group(2))] = m.group(1)
    return names


def make_pe(code, base, entry):
    """A PE32 file with the code as its one section, at RVA 0x1000 of an
    image based 0x1000 below the base (so the code is at the base)."""
    file_align = 0x200
    headers = 0x200
    raw = len(code) + (-len(code)) % file_align
    size = 0x1000 + len(code) + (-len(code)) % 0x1000
    dos = bytearray(0x40)
    dos[0:2] = b'MZ'
    struct.pack_into('<I', dos, 0x3C, 0x40)
    coff = struct.pack('<4sHHIIIHH', b'PE' + bytes(2), 0x14C, 1, 0, 0, 0, 0xE0, 0x0103)
    opt = bytearray(0xE0)
    struct.pack_into('<HBBIIIIIIIIIHHHHHHIIIIHHIIIIII', opt, 0,
                     0x10B, 0, 0,                   # magic, linker version
                     raw, 0, 0,                     # code, data, bss sizes
                     0x1000 + entry, 0x1000, 0x1000,  # entry, code, data
                     base - 0x1000, 0x1000, file_align,
                     4, 0, 0, 0, 4, 0,              # OS, image, subsystem versions
                     0, size, headers, 0,
                     1, 0,                          # native, no DLL flags
                     0x100000, 0x1000, 0x100000, 0x1000, 0, 16)
    section = struct.pack('<8sIIIIIIHHI', b'ell', len(code), 0x1000, raw, headers, 0, 0, 0, 0, 0xE0000060)
    out = bytearray(dos + coff + opt + section)
    out += bytes(headers - len(out))
    out += code + bytes(raw - len(code))
    return bytes(out)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    base = int(sys.argv[3], 16) if len(sys.argv) > 3 else DEFAULT_BASE
    data = open(src, 'rb').read()
    code_size, reloc_size, entry, imports = struct.unpack_from('<4I', data)
    code = bytearray(data[16:16 + code_size])
    relocs = struct.unpack_from('<%dI' % (reloc_size // 4), data, 16 + code_size)
    for r in relocs:
        value = struct.unpack_from('<I', code, r)[0]
        struct.pack_into('<I', code, r, (value + base) & 0xFFFFFFFF)
    names = kernel_names()
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    open(dst, 'wb').write(make_pe(bytes(code), base, entry))
    with open(dst + '.txt', 'w') as f:
        f.write('base %08x\nentry %08x\nimports %08x\n' % (base, base + entry, base + imports))
        a = imports
        while True:
            v = struct.unpack_from('<I', code, a)[0]
            if v == 0:
                break
            f.write('import %08x %s\n' % (base + a, names.get(v & 0x7FFFFFFF, 'ordinal_%d' % (v & 0x7FFFFFFF))))
            a += 4
        for r in relocs:
            f.write('reloc %08x\n' % (base + r))
    print('%s: %#x bytes at %08x, entry %08x, %d imports, %d relocations'
          % (dst, code_size, base, base + entry, (a - imports) // 4, len(relocs)))


if __name__ == '__main__':
    main()
