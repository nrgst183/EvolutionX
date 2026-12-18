#!/usr/bin/env python3
"""Name the XDK D3D's cached state globals in decompiled code.

  python -I tools/annotate_d3d.py build/export/decomp/text.c > build/export/text_d3d.c

XDK 5455's D3D inlines SetRenderState/SetTextureStageState for many states:
the code writes D3D's state arrays directly (and sets dirty bits in
0x00045708). Ghidra/IDA show those as dword_4xxxx globals; this rewrites them
as RS[D3DRS_...] and TSS[stage][D3DTSS_...], using the enum values in RXDK's
d3d8types.h (which match the XDK's).

  render states:       0x00045910 + 4 * D3DRS_*        (D3DRS_ALPHAFUNC = 58 at 0x000459F8)
  texture stage states: 0x00045710 + 0x80 * stage + 4 * D3DTSS_*
"""
import os
import re
import sys

RXDK = os.environ.get('RXDK', r'C:\ProgramData\RXDK')
HEADER = os.path.join(RXDK, 'sdk', 'include', 'd3d8types.h')
RS_BASE = 0x00045910
TSS_BASE = 0x00045710


def enum(prefix):
    values = {}
    for line in open(HEADER, encoding='utf-8', errors='replace'):
        m = re.match(r'\s*(%s\w+)\s*=\s*(\d+)' % prefix, line)
        if m and not m.group(1).endswith('MAX'):
            values.setdefault(int(m.group(2)), m.group(1))
    return values


def names():
    rs, tss = enum('D3DRS_'), enum('D3DTSS_')
    out = {}
    for value, name in rs.items():
        out[RS_BASE + 4 * value] = 'RS[%s]' % name
    for stage in range(4):
        for value, name in tss.items():
            out[TSS_BASE + 0x80 * stage + 4 * value] = 'TSS[%d][%s]' % (stage, name)
    out[0x00045708] = 'D3D_DirtyFlags'
    return out


def main():
    table = names()
    # Sanity: what the font's Render (0x00025520) was decoded as by hand.
    assert table[0x000459F8] == 'RS[D3DRS_ALPHAFUNC]'
    assert table[0x00045A80] == 'RS[D3DRS_FOGENABLE]'
    assert table[0x000457C0] == 'TSS[1][D3DTSS_COLOROP]'

    def sub(m):
        addr = int(m.group(1), 16)
        return table.get(addr, m.group(0))
    pattern = re.compile(r'\bdword_(4[0-9A-F]{4})\b')
    special = {'D3D_g_DeferredTextureState': 'TSS[0][D3DTSS_ADDRESSU]', 'D3D_g_DeferredRenderState': 'RS[D3DRS_FOGENABLE]'}
    for line in open(sys.argv[1], encoding='utf-8'):
        line = pattern.sub(sub, line)
        for k, v in special.items():
            line = line.replace(k, v)
        sys.stdout.write(line)


if __name__ == '__main__':
    main()
