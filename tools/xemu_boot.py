#!/usr/bin/env python3
"""Boot the built evoxdash.xbe in xemu and report how far startup got.

  python -I tools/xemu_boot.py [--ini PATH] [--boot SEC] [--keep] [--work DIR]

Builds a disc with the XBE as default.xbe (plus an evox.ini, if given, as
Q:\\evox.ini), and starts xemu with copies of the BIOS, MCPX ROM, EEPROM and
hard disk named in your xemu.toml, so your own files are never written. After
--boot seconds it stops the CPU through xemu's GDB stub (on a free port), reads EvoX's
globals by their symbols, lets it run a second and checks that the frame
loop's FPS timestamp moved, then kills xemu. Exit code 0 when startup finished and EvoX is drawing frames.

With --ingame it tests the in-game module instead: the disc's XBE gets
another title id, so EvoX takes the disc for a game and (with AutoLaunchGames
and IGR on, in the evox.ini it writes) launches it with the module, which
loads and runs EvoX again as the title. It then checks the loader's page,
that the module was loaded, and that it hooked the title's kernel imports
(and its gamepad code, if the title has XDK's), and that the title still
draws frames. --tsr 2 tests the debug module (TSR_Type 2) the same way.

--telnet --title FOLDER tests the debug module's RemoteX debugger: xemu gets
a network (NAT, with the guest's ports 21 and 23 forwarded to free local
ports), the disc gets FOLDER (a title that doesn't use the network: its
default.xbe and media, e.g. a built RXDK sample's XISO folder) as
D:/title, and EvoX boots without launching the disc. The test then has
EvoX launch D:/title/default.xbe through its FTP server (EXECUTE), which
puts the debug module in, logs in to the debugger and runs a few commands.
(EvoX itself as the title won't do here: it would start XNet too and take
the network adapter from the debugger.)

--igr --title FOLDER tests the in-game reset the same way: EvoX launches
FOLDER's default.xbe with the module, and the test presses the reset combo
(Start+Back+both triggers, the defaults) by writing it into the gamepad
report the module's hook is handed (a breakpoint on GamepadHook), then
checks that the module started the reset and that the dashboard came back.
The module only hooks titles built with Microsoft's XDK (it looks for XDK's
gamepad code in an XPP section), so FOLDER needs one: the unpacked original
(build/evoxdash.unpacked.xbe, given another title id) is one; RXDK-built
titles aren't.
"""
import argparse
import ftplib
import os
import random
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
RXDK = os.environ.get('RXDK', r'C:\ProgramData\RXDK')
LLVM_BIN = os.path.join(RXDK, 'llvm', 'xbox-windows-x64', 'bin')

# Globals to read: (symbol, kind). kind: ptr, u32, i32, bool, str, tsr
WATCH = [
    ('g_fpsLastTime', 'f32'),
    ('g_ini', 'ptr'),
    ('g_device', 'ptr'),
    ('g_menuDepth', 'i32'),
    ('g_menuMain', 'list'),
    ('g_menuTrainers', 'list'),
    ('g_menuStack', 'ptr'),
    ('g_skinSection', 'str'),
    ('g_xboxVersion', 'u32'),
    ('g_dashRoot', 'str'),
    ('g_runningFromDvd', 'bool'),
    ('g_msDashPath', 'str'),
    ('g_networkUp', 'bool'),
    ('g_igrEnabled', 'bool'),
    ('g_tsrType', 'i32'),
    ('g_useItems', 'bool'),
    ('g_screenSaverMinutes', 'i32'),
    ('g_shadeLevel', 'i32'),
    ('g_chameleonFound', 'bool'),
    ('g_chameleonLed', 'i32'),
    ('g_tsrParams', 'tsr'),
]


def toml_paths(path):
    out = {}
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r"\s*(\w+_path)\s*=\s*'([^']*)'", line)
        if m:
            out[m.group(1)] = m.group(2)
    return out


def symbols(exe, names):
    out = subprocess.run([os.path.join(LLVM_BIN, 'llvm-nm.exe'), exe], capture_output=True, text=True).stdout
    found = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            # C++ globals are mangled (?g_ini@@3PAVCIniFile@@A); take the plain name.
            m = re.match(r'\??_?(\w+?)(@@.*)?$', parts[2])
            name = m.group(1) if m else parts[2]
            if name in names:
                found[name] = int(parts[0], 16)
    return found


class Gdb:
    def __init__(self, port):
        self.s = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.buf = b''

    def packet(self):
        while True:
            self.buf = self.buf.lstrip(b'+')
            start = self.buf.find(b'$')
            if start >= 0:
                end = self.buf.find(b'#', start)
                if end >= 0 and len(self.buf) - end >= 3:
                    data = self.buf[start + 1:end]
                    self.buf = self.buf[end + 3:]
                    self.s.sendall(b'+')
                    return data
            chunk = self.s.recv(65536)
            if not chunk:
                raise ConnectionError('the debugger went away')
            self.buf += chunk

    def cmd(self, data):
        self.s.sendall(b'$' + data + b'#' + ('%02x' % (sum(data) & 0xFF)).encode())
        return self.packet()

    def drain(self):
        self.s.settimeout(0.3)
        try:
            while self.s.recv(65536):
                pass
        except (socket.timeout, TimeoutError):
            pass
        finally:
            self.s.settimeout(10)
        self.buf = b''

    def stop(self):
        # xemu's stub doesn't always reply to the interrupt: ask why it stopped.
        self.s.sendall(b'\x03')
        time.sleep(0.2)
        self.drain()
        self.cmd(b'?')
        self.drain()

    def go(self):
        self.s.sendall(b'$c#63')

    def go_from_break(self, addr):
        """Continues from a breakpoint at addr: xemu's stub doesn't step past
        one by itself (continuing hits it again at once), so take it out,
        single-step, and put it back."""
        self.cmd(b'z0,%x,1' % addr)
        self.cmd(b's')          # replies with the stop after one instruction
        self.cmd(b'Z0,%x,1' % addr)
        self.go()

    def mem(self, addr, size):
        r = self.cmd(b'm%x,%x' % (addr, size))
        return None if not r or r.startswith(b'E') else bytes.fromhex(r.decode())

    def regs(self):
        return struct.unpack('<10I', bytes.fromhex(self.cmd(b'g').decode()[:80]))


def bugcheck_stack(gdb, exe, esp, stop=True):
    """Prints what looks like the bug check's code and parameters (a code
    then four parameters, as KeBugCheckEx leaves them) and the addresses on
    the stack that are in the dashboard's code, by function."""
    if stop:
        gdb.stop()
        esp = gdb.regs()[4]
    raw =b''.join(gdb.mem(esp + i, 0x100) or b'' for i in range(0, 0x800, 0x100))
    words = struct.unpack('<%dI' % (len(raw) // 4), raw)
    out = subprocess.run([os.path.join(LLVM_BIN, 'llvm-nm.exe'), '-n', exe], capture_output=True, text=True).stdout
    funcs = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in 'tT':
            funcs.append((int(parts[0], 16), parts[2]))
    for i, w in enumerate(words):
        if w in (0x1E, 0x50, 0x7F, 0x8E) and i + 4 < len(words):
            print('  esp+%03x: bug check %#x? %s' % (i * 4, w, ' '.join('%08x' % x for x in words[i + 1:i + 5])))
        if funcs and funcs[0][0] <= w < 0x00600000:
            name = max(f for f in funcs if f[0] <= w)
            print('  esp+%03x: %08x %s+%#x' % (i * 4, w, name[1], w - name[0]))


LINK_STATUS = '_XNetGetEthernetLinkStatus@0'
ORIGINAL_LINK_STATUS = 0x0002C91E


def write_blank_xmu(path):
    """An empty 8 MB memory unit, as xemu's "New Image" makes one: a 4 KB
    FATX superblock (the rest 0xFF; random volume id, 4 sectors a cluster,
    root directory in cluster 1), then the FAT (its first two entries: the
    media byte and the root's end of chain), and zeros."""
    head = bytearray(b'\xff' * 0x1000)
    struct.pack_into('<4sIIIH', head, 0, b'FATX', random.getrandbits(32), 4, 1, 0)
    with open(path, 'wb') as f:
        f.write(head)
        f.write(struct.pack('<I', 0xFFFFFFF8))
        f.seek(0x7FFFFF)
        f.write(b'\0')


def connect_gdb(port):
    for attempt in range(20):
        try:
            return Gdb(port)
        except OSError:
            time.sleep(0.5)
    raise ConnectionError('no debugger on port %d' % port)


def unplug_cable(port, addr):
    """xemu was started halted (-S): stops the dashboard at its first
    XNetGetEthernetLinkStatus and makes the function return 0 (no link) from
    then on. Returns the debugger, with xemu running."""
    for attempt in range(20):
        try:
            gdb = Gdb(port)
            break
        except OSError:
            time.sleep(0.5)
    else:
        raise ConnectionError('no debugger on port %d' % port)
    if gdb.cmd(b'Z0,%x,1' % addr) != b'OK':
        raise RuntimeError('xemu refused the breakpoint')
    gdb.s.settimeout(120)
    gdb.go()
    stop = gdb.packet()     # the breakpoint (the boot animation comes first)
    gdb.s.settimeout(10)
    eip = gdb.regs()[8]
    gdb.cmd(b'z0,%x,1' % addr)
    if eip != addr:
        raise RuntimeError('stopped at %08x (%r), not at XNetGetEthernetLinkStatus' % (eip, stop))
    gdb.link_status = (addr, gdb.mem(addr, 3))      # for --ui's 'cable'
    if gdb.cmd(b'M%x,3:31c0c3' % addr) != b'OK':      # xor eax, eax; ret
        raise RuntimeError('could not patch XNetGetEthernetLinkStatus')
    print('no link: XNetGetEthernetLinkStatus at %08x now returns 0' % addr)
    # And stop at a bug check, where its code and parameters can be read.
    gdb.bugcheck = kernel_export(gdb, 95)       # KeBugCheckEx
    if gdb.bugcheck is not None:
        gdb.cmd(b'Z0,%x,1' % gdb.bugcheck)
    gdb.go()
    return gdb


def kernel_export(gdb, ordinal):
    """The address of the running kernel's export by ordinal."""
    base = 0x80010000
    raw = gdb.mem(base + 0x3C, 4)
    if raw is None:
        return None
    pe = base + struct.unpack('<I', raw)[0]
    raw = gdb.mem(pe + 0x78, 4)
    exports = base + struct.unpack('<I', raw)[0]
    first, count, _, functions = struct.unpack('<IIII', gdb.mem(exports + 0x10, 16))
    rva = struct.unpack('<I', gdb.mem(base + functions + 4 * (ordinal - first), 4))[0]
    return base + rva


def report_bugcheck(gdb, exe):
    """If the dashboard stopped at KeBugCheckEx (see unplug_cable): prints its
    code and parameters, and the dashboard's addresses on the stack."""
    if getattr(gdb, 'bugcheck', None) is None:
        return False
    eip, esp = gdb.regs()[8], gdb.regs()[4]
    if eip != gdb.bugcheck:
        return False
    words = struct.unpack('<6I', gdb.mem(esp, 24))
    print('bug check %#x (%08x %08x %08x %08x), called from %08x' % (words[1], words[2], words[3], words[4],
                                                                      words[5], words[0]))
    bugcheck_stack(gdb, exe, esp, stop=False)
    return True


def image_offset(gdb, exe, xbe_path):
    """The XBE may load at a different address than the linked exe says
    (supermariowar's was 0x1000 higher): find it by matching the start of
    the XBE's first section against guest memory."""
    d = open(xbe_path, 'rb').read()
    base = struct.unpack_from('<I', d, 0x104)[0]
    sections = struct.unpack_from('<I', d, 0x120)[0] - base
    va, vsize, raw = struct.unpack_from('<III', d, sections + 4)
    want = d[raw:raw + 64]
    got = gdb.mem(va, 64)
    return va, got == want


def describe(gdb, sym, name, kind):
    addr = sym.get(name)
    if addr is None:
        return '(no symbol)'
    if kind == 'str':
        raw = gdb.mem(addr, 128) or b''
        return repr(raw.split(b'\0')[0].decode('latin-1'))
    if kind.startswith('hex:'):
        raw = gdb.mem(addr, int(kind[4:], 0)) or b''
        return ' '.join(raw[i:i + 4].hex() for i in range(0, len(raw), 4))
    if kind == 'list':
        raw = gdb.mem(addr, 0x24) or b''
        if len(raw) < 0x24:
            return '(unreadable)'
        cursor, head, tail, index, array, sortStart, count, selected, scroll = struct.unpack('<9i', raw)
        return 'at %08x: count %d selected %d scroll %d head %08x' % (addr, count, selected, scroll, head & 0xFFFFFFFF)
    if kind == 'tsr':
        raw = gdb.mem(addr, 0x85) or b''
        if len(raw) < 0x85:
            return '(unreadable)'
        image = raw[3:0x83].split(b'\0')[0].decode('latin-1')
        return 'buttons %02x/%04x image %r region %d debug %d' % (raw[0], struct.unpack_from('<H', raw, 1)[0],
                                                                  image, raw[0x83], raw[0x84])
    raw = gdb.mem(addr, 4)
    if raw is None:
        return '(unreadable)'
    value = struct.unpack('<I', raw)[0]
    if kind == 'bool':
        return str(raw[0])
    if kind == 'f32':
        return '%.2f' % struct.unpack('<f', raw)[0]
    if kind == 'i32':
        return str(struct.unpack('<i', raw)[0])
    return '0x%08x' % value


def write_png(path, width, height, rows):
    """rows: bytes of RGB, one entry per row."""
    import zlib

    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body) & 0xFFFFFFFF)
    raw = b''.join(b'\0' + row for row in rows)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw, 6)))
        f.write(chunk(b'IEND', b''))


# --ui: gamepad input through the debugger. A breakpoint right after
# ReadGamepads' XInputGetState call; there the script's buttons are written
# over g_inputStates[0] (the controller in port 1), and ReadGamepads and the
# app then take them as pressed.
UI_DIGITAL = {'UP': 0x01, 'DOWN': 0x02, 'LEFT': 0x04, 'RIGHT': 0x08,
              'START': 0x10, 'BACK': 0x20, 'LTHUMB': 0x40, 'RTHUMB': 0x80}
UI_ANALOG = {'A': 0, 'B': 1, 'X': 2, 'Y': 3, 'BLACK': 4, 'WHITE': 5, 'LT': 6, 'RT': 7}
# The original XBE (no symbols): ReadGamepads 0x000267A0 calls
# XInputGetState at 0x000267DF; g_inputStates is at 0x00591AB0.
UI_ORIGINAL = (0x000267E4, 0x00591AB0)


def input_hook(exe):
    """(the address after ReadGamepads' XInputGetState call, g_inputStates)
    in the build, from its symbols; None if there are none (the original)."""
    if not os.path.exists(exe):
        return None
    nm = subprocess.run([os.path.join(LLVM_BIN, 'llvm-nm.exe'), exe], capture_output=True, text=True).stdout
    names = {}
    for line in nm.splitlines():
        parts = line.split()
        if len(parts) == 3:
            names[parts[2]] = int(parts[0], 16)
    func = next((n for n in names if 'ReadGamepads' in n), None)
    if func is None or '_g_inputStates' not in names:
        return None
    dis = subprocess.run([os.path.join(LLVM_BIN, 'llvm-objdump.exe'), '-d', '--no-show-raw-insn',
                          '--disassemble-symbols=' + func, exe], capture_output=True, text=True).stdout
    lines = [l for l in dis.splitlines() if re.match(r'\s*[0-9a-f]+:', l)]
    for i, line in enumerate(lines):
        if 'call' in line and 'XInputGetState@' in line and i + 1 < len(lines):
            return int(lines[i + 1].split(':')[0], 16), names['_g_inputStates']
    return None


def monitor(gdb, command):
    """Runs a QEMU monitor command through the stub (qRcmd); its output."""
    data = b'qRcmd,' + command.encode().hex().encode()
    gdb.s.sendall(b'$' + data + b'#' + ('%02x' % (sum(data) & 0xFF)).encode())
    text = b''
    while True:
        reply = gdb.packet()
        if reply.startswith(b'O') and reply != b'OK':
            text += bytes.fromhex(reply[1:].decode())
            continue
        return text.decode('latin-1')


class Fault(Exception):
    pass


def check_fault(gdb, traps, exe):
    """If the CPU is in a caught fault handler: print the fault and raise."""
    regs = gdb.regs()
    vector = traps.get(regs[8])
    if vector is None:
        return
    esp = regs[4]
    frame = struct.unpack('<4I', gdb.mem(esp, 16))
    # 13 and 14 push an error code before EIP.
    eip = frame[1] if vector in (13, 14) else frame[0]
    print('ui: FAULT: vector %d at eip %08x%s' % (vector, eip, ' (error %x)' % frame[0] if vector in (13, 14) else ''))
    if vector == 14:
        print('ui: page fault address %s' % re.search(r'CR2=([0-9a-f]+)', monitor(gdb, 'info registers')).group(1))
    if exe:
        bugcheck_stack(gdb, exe, esp, stop=False)
    raise Fault('vector %d at %08x' % (vector, eip))


def run_ui(gdb, script, out_dir, hook, exe=None):
    """Plays a --ui script: lines of
         press BUTTON [FRAMES]   hold it FRAMES frames (default 3), then let go as long
         hold BUTTON FRAMES      the same
         wait SECONDS            let it run
         shot NAME               capture the screen to OUT_DIR/NAME.png
       BUTTON: UP DOWN LEFT RIGHT START BACK LTHUMB RTHUMB A B X Y BLACK WHITE LT RT."""
    bp, states = hook
    # g_inputStates[0].Gamepad: wButtons at +4, bAnalogButtons[8] at +6.
    pad = states + 4

    def frames(state_list):
        if gdb.cmd(b'Z0,%x,1' % bp) != b'OK':
            raise RuntimeError('xemu refused the breakpoint')
        gdb.s.settimeout(30)
        at_break = False
        for buttons, analog in state_list:
            if at_break:
                gdb.go_from_break(bp)   # on to the next frame's read
            else:
                gdb.go()
            stop = gdb.packet()
            check_fault(gdb, traps, exe)
            at_break = True
            data = struct.pack('<H8B', buttons, *analog)
            reply = gdb.cmd(b'M%x,%x:%s' % (pad, len(data), data.hex().encode()))
            if os.environ.get('EVOX_UI_DEBUG'):
                print('ui: stop %r eip %08x write %r' % (stop[:12], gdb.regs()[8], reply))
        gdb.s.settimeout(10)
        gdb.cmd(b'z0,%x,1' % bp)

    os.makedirs(out_dir, exist_ok=True)
    traps = {}
    for number, raw in enumerate(open(script, encoding='utf-8'), 1):
        words = raw.split('#')[0].split()
        if not words:
            continue
        op = words[0].lower()
        if op in ('press', 'hold'):
            name = words[1].upper()
            count = int(words[2]) if len(words) > 2 else 3
            buttons, analog = 0, [0] * 8
            if name in UI_DIGITAL:
                buttons = UI_DIGITAL[name]
            elif name in UI_ANALOG:
                analog[UI_ANALOG[name]] = 255
            else:
                raise ValueError('%s:%d: no button %s' % (script, number, name))
            frames([(buttons, analog)] * count + [(0, [0] * 8)] * count)
        elif op == 'wait':
            gdb.go()
            time.sleep(float(words[1]))
            gdb.stop()
            check_fault(gdb, traps, exe)
        elif op == 'shot':
            capture_framebuffer(gdb, os.path.join(out_dir, words[1] + '.png'))
        elif op == 'catch':     # catch: stop at the CPU's fault handlers (divide, opcode, GPF, page fault)
            text = monitor(gdb, 'info registers')
            m = re.search(r'IDT=\s+([0-9a-f]+)', text)
            idt = int(m.group(1), 16)
            for vector in (0, 6, 13, 14):
                low, _, _, high = struct.unpack('<HHHH', gdb.mem(idt + 8 * vector, 8))
                handler = (high << 16) | low
                gdb.cmd(b'Z0,%x,1' % handler)
                traps[handler] = vector
            print('ui: catching faults at %s' % ', '.join('%d: %08x' % (v, h) for h, v in traps.items()))
        elif op == 'monitor':   # monitor COMMAND: a QEMU monitor command (e.g. info registers)
            print(monitor(gdb, ' '.join(words[1:])))
        elif op == 'where':     # where: the CPU's position and the dashboard's code on the stack
            regs = gdb.regs()
            print('ui: eip %08x esp %08x' % (regs[8], regs[4]))
            if exe:
                bugcheck_stack(gdb, exe, regs[4], stop=False)
        elif op == 'cable':     # cable: plug the cable in (puts back what --no-link patched)
            if getattr(gdb, 'link_status', None) is None:
                raise ValueError("%s:%d: 'cable' needs --no-link" % (script, number))
            addr, code = gdb.link_status
            gdb.cmd(b'M%x,%x:%s' % (addr, len(code), code.hex().encode()))
        elif op == 'peek':      # peek ADDRESS LENGTH (hex): print guest memory
            raw = gdb.mem(int(words[1], 16), int(words[2], 16))
            print('ui: %s: %s' % (words[1], raw.hex(' ') if raw else '(unreadable)'))
        else:
            raise ValueError('%s:%d: %s?' % (script, number, op))
        print('ui: %s' % ' '.join(words), flush=True)


def capture_framebuffer(gdb, path, width=640, height=480):
    """The NV2A's CRTC start register (0xFD600800) holds the physical address
    of the frame on screen; it's 32-bit X8R8G8B8, read through the kernel's
    0x80000000 mapping of physical memory."""
    reg = gdb.mem(0xFD600800, 4)
    if reg is None:
        print('capture: the CRTC register is not readable through the debugger')
        return
    start = struct.unpack('<I', reg)[0] & 0x03FFFFFF
    print('capture: frame at physical %08x' % start)
    rows = []
    pitch = width * 4
    for y in range(height):
        data = b''
        addr = 0x80000000 | (start + y * pitch)
        while len(data) < pitch:
            part = gdb.mem(addr + len(data), min(0x800, pitch - len(data)))
            if part is None:
                print('capture: unreadable at %08x' % (addr + len(data)))
                return
            data += part
        rows.append(b''.join(bytes((data[i + 2], data[i + 1], data[i])) for i in range(0, pitch, 4)))
    write_png(path, width, height, rows)
    print('capture: saved', path)


def set_title_id(xbe, title_id):
    d = bytearray(open(xbe, 'rb').read())
    base = struct.unpack_from('<I', d, 0x104)[0]
    cert = struct.unpack_from('<I', d, 0x118)[0] - base
    struct.pack_into('<I', d, cert + 8, title_id)
    open(xbe, 'wb').write(d)


def check_ingame(gdb, tsr):
    """The loader's page, the module (its address from the loader's data),
    and the hooks it put into the running title (EvoX itself, relaunched)."""
    hook, size = struct.unpack('<II', gdb.mem(0x80000010, 8))
    print('loader: hook %08x, size %#x' % (hook, size))
    code = struct.unpack('<I', gdb.mem(0x8000012F, 4))[0]
    header = struct.unpack('<4I', gdb.mem(0x8000011F, 16))
    print('module: code at %08x; header: code %#x, relocations %#x, entry %#x, imports %#x' % ((code,) + header))
    ok = hook == 0x8000014C and size == 0x4A2 and code != 0 and 0 < header[0] < 0x100000
    if not ok:
        return False
    end = code + header[0]
    title_id = struct.unpack('<I', gdb.mem(struct.unpack('<I', gdb.mem(0x10118, 4))[0] + 8, 4))[0]
    print('running title: id %08x' % title_id)
    thunks = struct.unpack('<I', gdb.mem(0x10158, 4))[0]
    hooked = []
    for i in range(400):
        v = struct.unpack('<I', gdb.mem(thunks + 4 * i, 4))[0]
        if v == 0:
            break
        if code <= v < end:
            hooked.append((i, v))
    print('kernel thunks at %08x: %d point into the module: %s'
          % (thunks, len(hooked), ', '.join('#%d -> %08x' % h for h in hooked)))
    # The launch parameters, in the module's copy of the loader's page
    # (g_params points 8 bytes into it).
    name = 'normal' if tsr == 1 else 'debug'
    m = os.path.join(ROOT, 'build', 'ell-src', name, 'ell_%s.map' % name)
    if os.path.exists(m):
        offsets = {}
        for line in open(m):
            parts = line.split()
            if len(parts) >= 3 and parts[0].startswith('0001:'):
                offsets[parts[1]] = int(parts[0][5:], 16)
        names = ['_g_params', '_g_gameRegion', '__ZL13g_resetThread', '_g_trainerFrame']
        if tsr == 2:
            # The debugger's: is the server listening, has a client come.
            names += ['__ZL20g_kernelDebugRoutine', '__ZL14g_trackThreads', '__ZL8g_frozen',
                      '__ZL10g_listener', '__ZL8g_client', '__ZL11g_lastError']
        for name in names:
            if name in offsets:
                v = struct.unpack('<I', gdb.mem(code + offsets[name], 4))[0]
                print('  %-22s %08x' % (name.lstrip('_'), v))
    # The normal module hooks 2; the debug one 7 more (memory, network).
    return len(hooked) == (2 if tsr == 1 else 9)


def module_map(tsr):
    """The module's symbols: offsets from its code (its link map)."""
    name = 'normal' if tsr == 1 else 'debug'
    offsets = {}
    for line in open(os.path.join(ROOT, 'build', 'ell-src', name, 'ell_%s.map' % name)):
        parts = line.split()
        if len(parts) >= 3 and parts[0].startswith('0001:'):
            offsets[parts[1]] = int(parts[0][5:], 16)
    return offsets


def xbe_title_id(path):
    d = open(path, 'rb').read(0x1000)
    base, cert = struct.unpack_from('<I', d, 0x104)[0], struct.unpack_from('<I', d, 0x118)[0]
    return struct.unpack_from('<I', d, cert - base + 8)[0]


def running_title_id(gdb):
    cert = gdb.mem(0x10118, 4)
    tid = cert and gdb.mem(struct.unpack('<I', cert)[0] + 8, 4)
    return struct.unpack('<I', tid)[0] if tid else None


def wait_for_stop(gdb, seconds):
    """Waits for the CPU to stop (a breakpoint); its eip, or None."""
    deadline = time.time() + seconds
    gdb.s.settimeout(1)
    try:
        while time.time() < deadline:
            try:
                gdb.packet()
                break
            except (socket.timeout, TimeoutError):
                continue
        else:
            return None
    finally:
        gdb.s.settimeout(10)
    return gdb.regs()[8]


IGR_DIGITAL = 0x30      # Start, Back (the low byte of wButtons)
IGR_ANALOG = (6, 7)     # the triggers (analog buttons 6 and 7)


def igr_check(gdb, sym, tsr, title_id, dash_id):
    """With the title running under the module: presses the reset combo at
    the module's gamepad hook and checks that the dashboard comes back."""
    offsets = module_map(tsr)
    code = None
    deadline = time.time() + 90
    while time.time() < deadline:
        gdb.stop()
        loaded = gdb.mem(0x8000012F, 4)
        if running_title_id(gdb) == title_id and loaded and struct.unpack('<I', loaded)[0]:
            code = struct.unpack('<I', loaded)[0]
            break
        gdb.go()
        time.sleep(3)
    if code is None:
        print('igr: the title (id %08x) never ran with the module' % title_id)
        return False
    print('igr: title %08x running, module code at %08x' % (title_id, code))
    hook = code + offsets['_GamepadHook']
    if gdb.cmd(b'Z0,%x,1' % hook) != b'OK':
        print('igr: xemu refused a breakpoint at %08x' % hook)
        return False
    gdb.go()
    eip = wait_for_stop(gdb, 20)
    if eip != hook:
        print('igr: GamepadHook (%08x) not reached (%s): the title\'s gamepad code isn\'t hooked'
              % (hook, 'stopped at %08x' % eip if eip else 'no stop'))
        gdb.stop()
        gdb.cmd(b'z0,%x,1' % hook)
        return False
    buttons = gdb.regs()[0] + 0x34
    state = bytearray(gdb.mem(buttons, 10))
    print('igr: GamepadHook reached; report buttons at %08x: %s' % (buttons, state.hex()))
    state[0] = IGR_DIGITAL
    for i in IGR_ANALOG:
        state[2 + i] = 0xFF
    gdb.cmd(b'M%x,%x:%s' % (buttons, len(state), state.hex().encode()))
    gdb.cmd(b'z0,%x,1' % hook)
    # The reset thread, started by the combo, before it reboots.
    thread = code + offsets['__ZL11ResetThreadPv@4']
    gdb.cmd(b'Z0,%x,1' % thread)
    gdb.go()
    eip = wait_for_stop(gdb, 10)
    flag = gdb.mem(code + offsets['_g_resetting'], 4)
    started = eip == thread and flag is not None and struct.unpack('<I', flag)[0] == 1
    print('igr: combo pressed (%s): %s' % (state.hex(), 'the reset thread started, g_resetting 1' if started
                                           else 'NO reset (%s)' % ('stopped at %08x' % eip if eip else 'no stop')))
    if eip is None:
        gdb.stop()
    gdb.cmd(b'z0,%x,1' % thread)
    gdb.go()
    if not started:
        return False
    deadline = time.time() + 90
    while time.time() < deadline:
        time.sleep(3)
        gdb.stop()
        if running_title_id(gdb) == dash_id:
            before = describe(gdb, sym, 'g_fpsLastTime', 'f32')
            gdb.go()
            time.sleep(1.5)
            gdb.stop()
            after = describe(gdb, sym, 'g_fpsLastTime', 'f32')
            gdb.go()
            if '(unreadable)' not in (before, after) and before != after:
                print('igr: the dashboard (%08x) is back and drawing frames' % dash_id)
                return True
            continue
        gdb.go()
    print('igr: the dashboard did not come back (running title %s)' % running_title_id(gdb))
    return False


def ftp_execute(port, xbe, seconds):
    """Has EvoX launch an XBE, through its FTP server (its port 21,
    forwarded to port; user xbox, password xbox)."""
    deadline = time.time() + seconds
    while time.time() < deadline:
        try:
            ftp = ftplib.FTP()
            ftp.connect('127.0.0.1', port, timeout=10)
            ftp.login('xbox', 'xbox')
            break
        except (OSError, EOFError, ftplib.Error):
            time.sleep(2)
    else:
        print('ftp: no answer on port %d' % port)
        return False
    try:
        print('ftp: %s' % ftp.sendcmd('EXECUTE %s' % xbe))
        ftp.close()
        return True
    except (OSError, EOFError, ftplib.Error) as e:
        print('ftp: %s' % e)
        return False


def telnet_check(port, seconds):
    """Logs in to the RemoteX debugger (its port 23, forwarded to port) and
    runs BPL and DB on the title's XBE header."""
    def read_until(marker, limit=10):
        data = b''
        end = time.time() + limit
        while marker not in data and time.time() < end:
            try:
                part = s.recv(4096)
            except (socket.timeout, TimeoutError):
                continue
            if not part:
                break
            data += part
        return data

    deadline = time.time() + seconds
    s = None
    banner = b''
    while time.time() < deadline:
        try:
            s = socket.create_connection(('127.0.0.1', port), timeout=5)
            s.settimeout(5)
            banner = read_until(b'V1.1', 5)
            # (Until the title is up, it may be the dashboard's own telnet
            # server.)
            if b'RemoteX Debugger' in banner:
                break
        except OSError:
            pass
        if s is not None:
            s.close()
            s = None
        time.sleep(2)
    if s is None:
        print('telnet: no debugger on port %d (last: %r)' % (port, banner))
        return False
    print('telnet: %r' % banner)
    out = {}
    for command, marker in ((b'BPL', b'3  :'), (b'DB 10000 20', b'00010010 :')):
        for c in command + b'\r':
            s.sendall(bytes((c,)))
        out[command] = read_until(marker)
        print('telnet: %s -> %r' % (command.decode(), out[command]))
    s.close()
    return (b'RemoteX Debugger V1.1' in banner and b'0  : Empty' in out[b'BPL'] and
            b'00010000 : 58 42 45 48' in out[b'DB 10000 20'])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--xbe', default=os.path.join(ROOT, 'build', 'vs-rxdk', 'Release', 'evoxdash.xbe'))
    ap.add_argument('--ini', help='an evox.ini to put on the disc')
    ap.add_argument('--copy', action='append', default=[], metavar='FOLDER',
                    help='a folder to put on the disc under its own name (e.g. your Skin folder); repeatable')
    ap.add_argument('--config', default=os.path.join(os.environ.get('APPDATA', ''), 'xemu', 'xemu', 'xemu.toml'))
    ap.add_argument('--xemu', help='xemu.exe (default: beside the MCPX ROM in xemu.toml)')
    ap.add_argument('--boot', type=float, default=35, help='seconds to let it boot before looking')
    ap.add_argument('--work', help='work folder (default: a new temp folder; must have no spaces in its path)')
    ap.add_argument('--keep', action='store_true', help='keep the work folder')
    ap.add_argument('--capture', metavar='PNG',
                    help='save the frame being displayed (read from guest memory through the debugger)')
    ap.add_argument('--show', action='store_true',
                    help="just boot it and leave xemu open (no debugger checks) until it's closed")
    ap.add_argument('--ingame', action='store_true',
                    help='test the in-game module (see above)')
    ap.add_argument('--tsr', type=int, choices=(1, 2), default=1,
                    help='with --ingame: the module to test (TSR_Type; 2 is the debug one)')
    ap.add_argument('--telnet', action='store_true',
                    help='with --ingame --tsr 2 and --title: launch the title and log in to the debugger')
    ap.add_argument('--igr', action='store_true',
                    help='with --ingame and --title: launch the title, press the reset combo, and check that '
                         'the dashboard comes back')
    ap.add_argument('--title', metavar='FOLDER',
                    help='for --telnet and --igr: a title to launch (its default.xbe and files)')
    ap.add_argument('--xmu', metavar='IMAGE',
                    help="a memory unit in controller 1's slot A: a copy of IMAGE, or 'blank' for a new, empty "
                         'one (formatted as xemu does)')
    ap.add_argument('--no-link', action='store_true',
                    help="the network cable unplugged: xemu's PHY always has a link, so the dashboard's "
                         'XNetGetEthernetLinkStatus is made to say 0 (through the debugger, from reset)')
    ap.add_argument('--run', metavar='CMD',
                    help="after the boot, run CMD (a shell command) against EvoX's servers: xemu gets a network "
                         'with the guest ports 21 (FTP), 23 (telnet) and 731 (debug server) forwarded, and CMD '
                         'gets the local ports as EVOX_FTP_PORT, EVOX_TELNET_PORT and EVOX_DEBUG_PORT; '
                         "exits with CMD's exit code")
    ap.add_argument('--ui', metavar='SCRIPT',
                    help='after the boot, play SCRIPT (gamepad presses, waits and screenshots; see run_ui) '
                         'through the debugger')
    ap.add_argument('--ui-out', metavar='DIR', default='.', help="where --ui's screenshots go")
    ap.add_argument('--break', dest='breaks', metavar='ADDR[,ADDR...]',
                    help='hex addresses: xemu starts halted, and each time one of them is reached during '
                         'the boot it is printed (then the boot carries on)')
    args = ap.parse_args()
    if args.telnet and not (args.ingame and args.tsr == 2 and args.title):
        sys.exit('--telnet goes with --ingame --tsr 2 --title FOLDER')
    if args.igr and not (args.ingame and args.title and not args.telnet):
        sys.exit('--igr goes with --ingame --title FOLDER (and not --telnet)')

    exe = os.path.splitext(args.xbe)[0] + '.exe'
    sym = symbols(exe, {n for n, _ in WATCH} | {LINK_STATUS})
    if args.no_link and LINK_STATUS not in sym:
        # No symbols: the original's (XDK 5455's, symbols/xdk.txt).
        sym[LINK_STATUS] = ORIGINAL_LINK_STATUS
        print('no symbols: taking XNetGetEthernetLinkStatus to be the original\'s, %08x' % ORIGINAL_LINK_STATUS)
    paths = toml_paths(args.config)
    for key in ('bootrom_path', 'flashrom_path', 'eeprom_path', 'hdd_path'):
        if not os.path.exists(paths.get(key, '')):
            sys.exit('%s: no %s' % (args.config, key))
    xemu = args.xemu or os.path.join(os.path.dirname(paths['bootrom_path']), 'xemu.exe')

    work = args.work or tempfile.mkdtemp(prefix='evoxboot_')
    os.makedirs(work, exist_ok=True)
    if ' ' in work:
        sys.exit('the work folder path has a space; xemu splits its own path at spaces')
    proc = None
    # A free port of its own for xemu's GDB stub (not the default 1234, which
    # another xemu may be using).
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        port = probe.getsockname()[1]
    # The work folder gets copies of the BIOS, ROM, EEPROM and hard disk.
    need = sum(os.path.getsize(paths[k]) for k in ('bootrom_path', 'flashrom_path', 'eeprom_path', 'hdd_path'))
    free = shutil.disk_usage(work).free
    if free < need + (256 << 20):
        if not args.work:
            shutil.rmtree(work, ignore_errors=True)
        sys.exit('not enough disk space for the work folder: %d MB free, %d MB needed'
                 % (free >> 20, (need >> 20) + 256))
    telnet_port = ftp_port = None
    if args.telnet or args.igr:
        with socket.socket() as probe, socket.socket() as probe2:
            probe.bind(('127.0.0.1', 0))
            probe2.bind(('127.0.0.1', 0))
            telnet_port = probe.getsockname()[1]
            ftp_port = probe2.getsockname()[1]
    run_ports = {}
    if args.run:
        for guest, name in ((21, 'EVOX_FTP_PORT'), (23, 'EVOX_TELNET_PORT'), (731, 'EVOX_DEBUG_PORT')):
            with socket.socket() as probe:
                probe.bind(('127.0.0.1', 0))
                run_ports[guest] = (name, probe.getsockname()[1])
    try:
        disc = os.path.join(work, 'disc')
        os.makedirs(disc, exist_ok=True)
        shutil.copy(args.xbe, os.path.join(disc, 'default.xbe'))
        if args.telnet or args.igr:
            shutil.copytree(args.title, os.path.join(disc, 'title'))
            args.ini = os.path.join(work, 'evox.ini')
            with open(args.ini, 'w') as f:
                f.write('[Misc]\nIGR = Yes\nAutoLaunchGames = No\nTSR_Type = %d\n' % args.tsr)
        elif args.ingame:
            set_title_id(os.path.join(disc, 'default.xbe'), 0x54455354)    # "TEST"
            args.ini = os.path.join(work, 'evox.ini')
            with open(args.ini, 'w') as f:
                f.write('[Misc]\nIGR = Yes\nAutoLaunchGames = Yes\nTSR_Type = %d\n' % args.tsr)
        for folder in args.copy:
            shutil.copytree(folder, os.path.join(disc, os.path.basename(os.path.normpath(folder))))
        if args.ini:
            shutil.copy(args.ini, os.path.join(disc, 'evox.ini'))
        files = {}
        for key, name in (('bootrom_path', 'mcpx.bin'), ('flashrom_path', 'bios.bin'),
                          ('eeprom_path', 'eeprom.bin'), ('hdd_path', 'hdd.qcow2')):
            files[key] = os.path.join(work, name)
            shutil.copy(paths[key], files[key])
        shutil.copy(xemu, os.path.join(work, 'xemu.exe'))
        xmu = None
        if args.xmu:
            xmu = os.path.join(work, 'xmu.bin')
            if args.xmu == 'blank':
                write_blank_xmu(xmu)
            else:
                shutil.copy(args.xmu, xmu)

        def launch(iso, forwards):
            """Starts xemu with the disc and (guest, host) TCP ports forwarded
            (none: no network)."""
            config = os.path.join(work, 'xemu.toml')
            with open(config, 'w') as f:
                f.write("[general]\nshow_welcome = false\n\n")
                if forwards:
                    f.write("[net]\nenable = true\nbackend = 'nat'\n\n[net.nat]\nforward_ports = [%s]\n\n"
                            % ', '.join('{ host = %d, guest = %d }' % (host, guest) for guest, host in forwards))
                else:
                    f.write("[net]\nenable = false\n\n")
                f.write("[sys]\nmem_limit = '64'\n\n[sys.files]\n")
                for key, value in files.items():
                    f.write("%s = '%s'\n" % (key, value))
                f.write("dvd_path = '%s'\n" % iso)
                # A controller in port 1, driven by the keyboard (xemu's default
                # key mapping), so --show runs can be used.
                f.write("\n[input.bindings]\nport1_driver = 'usb-xbox-gamepad'\nport1 = 'keyboard'\n")
                if args.xmu:
                    # A memory unit in the controller's slot A (type 1: XMU).
                    f.write("\n[input.peripherals.port1]\nperipheral_type_0 = 1\nperipheral_param_0 = '%s'\n" % xmu)
            si = subprocess.STARTUPINFO()
            si.dwFlags = 1          # STARTF_USESHOWWINDOW
            # Minimized and muted (SDL's dummy audio driver), except for --show.
            si.wShowWindow = 4 if args.show else 7      # SW_SHOWNOACTIVATE / SW_SHOWMINNOACTIVE
            env = dict(os.environ)
            if not args.show:
                env['SDL_AUDIODRIVER'] = 'dummy'
            log = open(os.path.join(work, 'xemu.log'), 'a')
            return subprocess.Popen([os.path.join(work, 'xemu.exe'), '-config_path', config, '-dvd_path', iso,
                                     '-gdb', 'tcp:127.0.0.1:%d' % port] + (['-S'] if args.no_link or args.breaks else []),
                                    cwd=work, env=env, startupinfo=si, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=0x00004000)   # BELOW_NORMAL: xemu is heavy

        iso = os.path.join(work, 'boot.iso')
        subprocess.run([os.path.join(RXDK, 'tools', 'xdvdfs.exe'), 'pack', disc, iso], check=True,
                       stdout=subprocess.DEVNULL)
        if args.run:
            forwards = [(guest, host) for guest, (name, host) in run_ports.items()]
        else:
            forwards = [(21, ftp_port), (23, telnet_port)] if args.telnet or args.igr else []
        proc = launch(iso, forwards)
        if args.show:
            print('xemu started; close its window when done')
            proc.wait()
            return 0
        gdb = None
        if args.no_link:
            gdb = unplug_cable(port, sym[LINK_STATUS])
        breaks = [int(a, 16) for a in args.breaks.split(',')] if args.breaks else []
        if breaks:
            gdb = gdb or connect_gdb(port)
            for addr in breaks:
                if gdb.cmd(b'Z0,%x,1' % addr) != b'OK':
                    sys.exit('xemu refused a breakpoint at %08x' % addr)
            gdb.go()
        print('xemu started; waiting %.0f s for the boot' % args.boot)
        deadline = time.time() + args.boot
        hits = {}
        while time.time() < deadline:
            if proc.poll() is not None:
                print('xemu exited early (code %s): a halt or a crash' % proc.returncode)
                return 1
            if not breaks:
                time.sleep(1)
                continue
            gdb.s.settimeout(1)
            try:
                gdb.packet()
            except (socket.timeout, TimeoutError):
                continue
            finally:
                gdb.s.settimeout(10)
            eip = gdb.regs()[8]
            hits[eip] = hits.get(eip, 0) + 1
            print('break: %08x reached' % eip, flush=True)
            if eip in breaks:
                gdb.go_from_break(eip)
            else:
                gdb.go()
        if breaks:
            gdb.stop()
            for addr in breaks:
                gdb.cmd(b'z0,%x,1' % addr)
                print('break: %08x reached %d times' % (addr, hits.get(addr, 0)))
            gdb.go()

        if args.ui:
            hook = input_hook(exe)
            gdb = gdb or Gdb(port)
            gdb.stop()
            if hook is None:
                hook = UI_ORIGINAL
                code = gdb.mem(UI_ORIGINAL[0] - 5, 1)
                if code != b'\xe8':     # call
                    print('ui: no symbols, and not the original XBE (%r at %08x)' % (code, UI_ORIGINAL[0] - 5))
                    return 1
            print('ui: input at %08x, g_inputStates %08x' % hook)
            try:
                run_ui(gdb, args.ui, args.ui_out, hook, exe if os.path.exists(exe) else None)
            except Fault:
                return 1
            gdb.go()
            if not args.run:
                return 0

        if args.run:
            env = dict(os.environ)
            env.update({name: str(host) for name, host in run_ports.values()})
            return subprocess.run(args.run, shell=True, env=env).returncode

        if args.igr:
            ok = ftp_execute(ftp_port, 'D:\\title\\default.xbe', 60)
            if ok:
                gdb = gdb or Gdb(port)
                ok = igr_check(gdb, sym, args.tsr, xbe_title_id(os.path.join(args.title, 'default.xbe')),
                               xbe_title_id(args.xbe))
            print('\n==== %s' % ('PASS: the reset combo brought the dashboard back' if ok else 'FAIL'))
            return 0 if ok else 1
        telnet_ok = None
        if args.telnet:
            telnet_ok = ftp_execute(ftp_port, 'D:\\title\\default.xbe', 60) and telnet_check(telnet_port, 90)
        gdb = gdb or Gdb(port)
        gdb.stop()
        if args.ingame:
            # EvoX relaunches the disc each time it starts, so it may be
            # between titles: try again a little later.
            for attempt in range(6):
                try:
                    ok = check_ingame(gdb, args.tsr)
                    break
                except TypeError:   # memory not readable
                    print('(between titles; trying again)')
                    gdb.go()
                    time.sleep(3)
                    gdb.stop()
            else:
                ok = False
            # The title is EvoX again: its frame loop's FPS timestamp should
            # move (it doesn't if the box has stopped in a bug check). It may
            # be between titles: then try again.
            running = args.telnet       # (another title: the debugger answering will do)
            for attempt in range(0 if args.telnet else 4):
                before = describe(gdb, sym, 'g_fpsLastTime', 'f32')
                gdb.go()
                time.sleep(1.5)
                gdb.stop()
                after = describe(gdb, sym, 'g_fpsLastTime', 'f32')
                if '(unreadable)' in (before, after):
                    continue
                running = after != before
                break
            if not args.telnet:
                print('title g_fpsLastTime %s, after 1.5 s %s: %s'
                      % (before, after, 'running' if running else 'NOT RUNNING'))
            ok = ok and running
            if args.capture:
                capture_framebuffer(gdb, args.capture)
            gdb.go()
            if telnet_ok is not None:
                print('telnet: %s' % ('the debugger answered' if telnet_ok else 'FAIL'))
                ok = ok and telnet_ok
            print('\n==== %s' % ('PASS: the in-game module is loaded, hooked the title, and the title runs' if ok else 'FAIL'))
            return 0 if ok else 1
        eax, ecx, edx, ebx, esp, ebp, esi, edi, eip, eflags = gdb.regs()
        print('stopped at eip %08x (edx %08x)' % (eip, edx))
        if report_bugcheck(gdb, exe):
            print('\n==== FAIL')
            return 1
        va, same = image_offset(gdb, exe, args.xbe)
        print('XBE first section at %08x: %s' % (va, 'matches the build' if same else 'DOES NOT match the build'))
        values = {}
        for name, kind in WATCH:
            values[name] = describe(gdb, sym, name, kind)
            print('  %-22s %s' % (name, values[name]))
        gdb.go()
        time.sleep(1.5)
        gdb.stop()
        ticks = describe(gdb, sym, 'g_fpsLastTime', 'f32')
        print('  g_fpsLastTime after 1.5 s: %s' % ticks)
        if args.capture:
            capture_framebuffer(gdb, args.capture)
        gdb.go()
        alive = same and ticks != values['g_fpsLastTime'] and values['g_ini'] not in ('0x00000000', '(unreadable)')
        bugcheck = eip >= 0x80000000 and edx == 0x3FD
        if bugcheck:
            print('looks like the kernel bug check loop')
            bugcheck_stack(gdb, exe, esp)
        print('\n==== %s' % ('PASS: startup finished, EvoX is drawing frames' if alive and not bugcheck else 'FAIL'))
        return 0 if alive and not bugcheck else 1
    finally:
        if proc is not None and proc.poll() is None:
            proc.kill()
            proc.wait()
        if args.keep:
            print('kept', work)
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
