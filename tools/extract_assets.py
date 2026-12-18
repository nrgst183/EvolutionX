#!/usr/bin/env python3
"""Extract the resources compiled into evoxdash.xbe into assets/.

  python -I tools/extract_assets.py build/evoxdash.unpacked.xbe

The RXDK build embeds them (rxdk/EvoX-Xbox.vcxproj, RxdkEmbed) as sections the
code reads with XLoadSection (src/app/Assets.cpp). They're committed in
assets/; this is how they were taken from the original XBE.

  font.xpr  0x00083750  the menu font: a texture and its glyph table
  media.xpr 0x000CF240  textures (xray1.bmp, xray2.bmp, ...)
  logo.xbg  0x0033D240  a mesh (one frame)
  ell_normal.bin  0x00095D68  the in-game module, TSR_Type 1 (IGR, trainers)
  ell_debug.bin   0x0009D0E8  the in-game module, TSR_Type 2 (plus the debugger)
  ell_loader.bin  0x00596473  the loader InstallInGameModule copies to 0x80000010
"""
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'assets')


def sections(d):
    base = struct.unpack_from('<I', d, 0x104)[0]
    count, headers = struct.unpack_from('<II', d, 0x11C)
    for i in range(count):
        o = headers - base + i * 0x38
        _, va, vsize, raw, rsize = struct.unpack_from('<IIIII', d, o)
        yield va, vsize, raw, rsize


def read(d, va, size):
    for sva, vsize, raw, rsize in sections(d):
        if sva <= va and va + size <= sva + vsize:
            off = va - sva
            data = d[raw + off:raw + min(off + size, rsize)]
            return data + bytes(size - len(data))
    raise ValueError(f'{va:#x}+{size:#x} is not inside one section')


def xpr(d, va):
    magic, total, header = struct.unpack('<4sII', read(d, va, 12))
    if magic != b'XPR0':
        raise ValueError(f'{va:#x}: not an XPR')
    return read(d, va, total)


def xbg(d, va):
    magic, frames, sys_size, vid_size = struct.unpack('<IIII', read(d, va, 16))
    if magic != 0x02474258:   # 'XBG\x02'
        raise ValueError(f'{va:#x}: not an XBG')
    return read(d, va, 16 + sys_size + vid_size)


def ell(d, va):
    # An in-game module: code size, relocation table size, entry point and
    # import table offsets, then the code and the relocations.
    code, relocs, entry, imports = struct.unpack('<IIII', read(d, va, 16))
    if entry >= code or imports >= code or relocs % 4 != 0:
        raise ValueError(f'{va:#x}: not an in-game module')
    return read(d, va, 16 + code + relocs)


def ell_loader(d, va):
    # The loader's size is the dword right after it (0x00596915) and its
    # own second dword; its first is the hook's address.
    hook, size = struct.unpack('<II', read(d, va, 8))
    if hook != 0x8000014C or struct.unpack('<I', read(d, va + size, 4))[0] != size:
        raise ValueError(f'{va:#x}: not the in-game module loader')
    return read(d, va, size)


ASSETS = [('font.xpr', 0x00083750, xpr), ('media.xpr', 0x000CF240, xpr), ('logo.xbg', 0x0033D240, xbg),
          ('ell_normal.bin', 0x00095D68, ell), ('ell_debug.bin', 0x0009D0E8, ell),
          ('ell_loader.bin', 0x00596473, ell_loader)]


def main():
    d = open(sys.argv[1], 'rb').read()
    os.makedirs(OUT, exist_ok=True)
    for name, va, reader in ASSETS:
        data = reader(d, va)
        with open(os.path.join(OUT, name), 'wb') as f:
            f.write(data)
        print(f'{name}: {len(data):#x} bytes')


if __name__ == '__main__':
    main()
