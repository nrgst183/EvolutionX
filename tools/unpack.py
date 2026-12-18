"""Unpack evoxdash.xbe: the release XBE is a packer stub wrapping a compressed XBE.

The stub's entry point allocates a buffer, calls its decompressor (0x127F0) to
expand the payload at 0x12C78 into it, then maps the result as a new XBE image.
This script emulates only the decompressor call with unicorn and writes the
decompressed XBE file.

usage: python -I tools/unpack.py <packed.xbe> <out.xbe>
"""
import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_MEM_UNMAPPED
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EIP

BASE = 0x10000          # XBE base address
DECOMP = 0x127F0        # decompressor wrapper in the stub
OUT_PTR = 0x129F8       # global: pointer to the output buffer
PAYLOAD = 0x12C78       # payload header: [0] thunk offset, [4] size, [8] packed size
BUF = 0x01000000        # where we put the output buffer
STACK = 0x00F00000
SENTINEL = 0x00D00000   # return address; outside the stack mapping


def align(n, a=0x1000):
    return (n + a - 1) & ~(a - 1)


def main(src, dst):
    data = open(src, 'rb').read()
    # One section, raw offset == va - BASE, so the file maps flat at BASE.
    image_size = struct.unpack_from('<I', data, 0x10C)[0]
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(BASE, align(max(image_size, len(data))))
    uc.mem_write(BASE, data)

    p = PAYLOAD - BASE
    thunk_off, out_size, packed_size = struct.unpack_from('<III', data, p)
    print(f'payload: thunk offset {thunk_off:#x}, size {out_size:#x}, packed {packed_size:#x}')

    buf_size = align(out_size + 0x200000)   # the stub reserves the same slack
    uc.mem_map(BUF, buf_size)
    uc.mem_write(OUT_PTR, struct.pack('<I', BUF))

    uc.mem_map(STACK - 0x100000, 0x100000)
    uc.mem_map(SENTINEL, 0x1000)
    esp = STACK - 0x100
    uc.mem_write(esp, struct.pack('<I', SENTINEL))
    uc.reg_write(UC_X86_REG_ESP, esp)

    def unmapped(uc, access, addr, size, value, _):
        print(f'unmapped access {access} at {addr:#x} (eip {uc.reg_read(UC_X86_REG_EIP):#x})')
        return False
    uc.hook_add(UC_HOOK_MEM_UNMAPPED, unmapped)

    uc.emu_start(DECOMP, SENTINEL)
    out = bytes(uc.mem_read(BUF, out_size))
    if out[:4] != b'XBEH':
        sys.exit(f'decompressed data does not start with XBEH: {out[:16].hex()}')
    # The packer's loader reads the entry point and kernel thunk address in
    # plain form, so they are stored unscrambled. Scramble them with the retail
    # keys so standard XBE loaders (IDA, xemu, xbe.py) read them correctly.
    out = bytearray(out)
    entry, thunk = struct.unpack_from('<I', out, 0x128)[0], struct.unpack_from('<I', out, 0x158)[0]
    print(f'entry {entry:#x}, kernel thunk {thunk:#x}')
    struct.pack_into('<I', out, 0x128, entry ^ 0xA8FC57AB)
    struct.pack_into('<I', out, 0x158, thunk ^ 0x5B6D40B6)
    open(dst, 'wb').write(out)
    print(f'wrote {dst} ({len(out):#x} bytes)')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
