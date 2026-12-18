#!/usr/bin/env python3
"""Print the settings screen's dialogs (the yes/no box at 0x00095660 and the
on-screen keyboard at 0x000951B0) as C initializers for src/ui/Keypad.cpp.

  python -I tools/dump_keypads.py build/evoxdash.unpacked.xbe
"""
import struct
import sys


def main():
    d = open(sys.argv[1], 'rb').read()

    def r(va):
        for sva, raw, sz in ((0x7D5C0, 0x6E000, 0x610C), (0x836E0, 0x75000, 0x353488)):
            if sva <= va < sva + sz:
                return va - sva + raw
        raise ValueError(hex(va))

    def ws(va):
        if va == 0:
            return 'NULL'
        o = r(va)
        s = b''
        while d[o:o + 2] != b'\0\0':
            s += d[o:o + 2]
            o += 2
        text = s.decode('utf-16le').replace('\\', '\\\\').replace('"', '\\"')
        return 'L"%s"' % text

    for name, va in (('g_yesNoDialog', 0x95660), ('g_keyboardDialog', 0x951B0)):
        x, y, w, h, unknown, edit = struct.unpack_from('<4fII', d, r(va))
        print('// %#010x' % va)
        print('%s: x %g y %g w %g h %g unknown %#x edit %#x' % (name, x, y, w, h, unknown, edit))
        for row in range(3):
            for col in range(14):
                o = r(va) + 24 + 28 * (row * 14 + col)
                label, k1, action, kx, ky, kw, kh = struct.unpack_from('<III4f', d, o)
                if label == 0 and k1 == 0:
                    continue
                print('  [%d][%2d] {%s, %#x, %#x, %g, %g, %g, %g},' % (row, col, ws(label), k1, action, kx, ky, kw, kh))


if __name__ == '__main__':
    main()
