#!/usr/bin/env python3
"""Checks the decompiled source's floating-point constants against the
original: for each function the source names by address (a "// 0x000XXXXX"
comment right above its definition), the floats the original's code uses
(float-looking immediates, and float/double loads from .rdata) are compared
with the numbers written in the source's body. Screen coordinates, colours
as fractions, timings: a wrong one is easy to make and hard to see.

  python -I tools/float_audit.py [--all]

Prints, per function, the original's floats the source doesn't have ("only
in the original"; marked "(in the file)" when the same file has the number
elsewhere, e.g. in a helper the original inlined), and with --all also the
source's numbers the original doesn't use.

Some hits are integers whose bits happen to read as a tidy float (an access
mask 0xC0100000 reads as -2.25, a few flag words as 3381.2 or 957.55): look
at the instruction before taking one for a wrong constant.
"""
import argparse
import math
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import capstone  # noqa: E402
import xbe  # noqa: E402

RDATA = (0x7D5C0, 0x7D5C0 + 0x611C)


def nice(f):
    """A float someone would write: finite, not tiny or huge, few digits."""
    if not math.isfinite(f) or f == 0.0:
        return False
    a = abs(f)
    if a < 1e-4 or a > 1e7:
        return False
    for digits in range(0, 5):
        if abs(round(f, digits) - f) < 1e-6 * max(1.0, a):
            return True
    return False


def key(f):
    return float('%.5g' % f)


def original_floats(x, md, start, size):
    found = set()
    o = x.offset(start)
    if o is None:
        return found
    for insn in md.disasm(x.data[o:o + size], start):
        ops = insn.op_str
        # Immediates: push imm32, mov dword ptr [...], imm32.
        m = re.search(r'(?:^|, )(0x[0-9a-f]{8})$', ops)
        if m and (insn.mnemonic == 'push' or (insn.mnemonic == 'mov' and 'dword ptr' in ops)):
            value = int(m.group(1), 16)
            if 0x3A000000 <= (value & 0x7FFFFFFF) <= 0x4C000000:
                f = struct.unpack('<f', struct.pack('<I', value))[0]
                if nice(f):
                    found.add(key(f))
        # Loads from .rdata.
        m = re.search(r'(dword|qword) ptr \[(0x[0-9a-f]+)\]', ops)
        if m:
            addr = int(m.group(2), 16)
            if RDATA[0] <= addr < RDATA[1]:
                fo = x.offset(addr)
                if fo is not None:
                    if m.group(1) == 'dword':
                        f = struct.unpack_from('<f', x.data, fo)[0]
                    else:
                        f = struct.unpack_from('<d', x.data, fo)[0]
                    if nice(f):
                        found.add(key(f))
    return found


NUMBER = re.compile(r'(?<![\w.])(\d+\.\d*(?:[eE][-+]?\d+)?|\.\d+(?:[eE][-+]?\d+)?|\d+)[fF]?(?![\w.])')


def source_numbers(text):
    out = set()
    # Drop comments, strings and hex numbers first.
    text = re.sub(r'//[^\n]*|/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'L?"(?:\\.|[^"\\])*"', ' ', text)
    text = re.sub(r'0[xX][0-9a-fA-F]+', ' ', text)
    for m in NUMBER.finditer(text):
        try:
            f = float(m.group(1))
        except ValueError:
            continue
        if f != 0.0:
            out.add(key(f))
            # Divisions by N are often multiplications by 1/N in the binary.
            out.add(key(1.0 / f))
            out.add(key(-f))
    return out


def functions_in_source():
    """{address: (file, body text)} for each "// 0xADDR" right above a definition."""
    found = {}
    for folder, _, files in os.walk(os.path.join(ROOT, 'src')):
        for name in files:
            if not name.endswith('.cpp'):
                continue
            path = os.path.join(folder, name)
            lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
            for i, line in enumerate(lines):
                m = re.match(r'// (0x[0-9A-Fa-f]{8})\b', line)
                if not m:
                    continue
                # The definition: the next line at column 0 that isn't a comment.
                j = i + 1
                while j < len(lines) and lines[j].startswith('//'):
                    j += 1
                if j >= len(lines) or not re.match(r'[A-Za-z_]', lines[j]) or lines[j].rstrip().endswith(';'):
                    continue
                k = j
                while k < len(lines) and lines[k] != '}':
                    k += 1
                found[int(m.group(1), 16)] = (os.path.relpath(path, ROOT).replace('\\', '/'),
                                             '\n'.join(lines[j:k + 1]))
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--all', action='store_true', help="also list the source's numbers the original doesn't use")
    args = ap.parse_args()
    x = xbe.Xbe(os.path.join(ROOT, 'build', 'evoxdash.unpacked.xbe'))
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    sizes = {}
    for line in open(os.path.join(ROOT, 'build', 'export', 'functions.tsv')).read().splitlines()[1:]:
        parts = line.split('\t')
        sizes[int(parts[0], 16)] = int(parts[1])
    files = {}
    funcs = functions_in_source()
    for addr, (path, body) in funcs.items():
        files.setdefault(path, '')
        files[path] += body + '\n'
    file_numbers = {path: source_numbers(open(os.path.join(ROOT, path), encoding='utf-8', errors='replace').read())
                    for path in files}

    problems = 0
    for addr in sorted(funcs):
        if addr not in sizes:
            continue
        path, body = funcs[addr]
        orig = original_floats(x, md, addr, sizes[addr])
        if not orig:
            continue
        src = source_numbers(body)
        missing = sorted(f for f in orig if f not in src)
        lines = []
        for f in missing:
            lines.append('    only in the original: %g%s' % (f, ' (in the file)' if f in file_numbers[path] else ''))
        if args.all:
            extra = sorted(f for f in source_numbers(body) if f > 0 and f not in orig and
                           re.search(r'\d\.\d*f|\d\.\d+', body) and key(1.0 / f) not in orig and f != int(f) or
                           (f == int(f) and False))
            for f in extra:
                lines.append('    only in the source: %g' % f)
        if lines:
            problems += sum(1 for l in lines if 'in the file' not in l)
            print('%08X %s' % (addr, path))
            print('\n'.join(lines))
    print('\n%d function(s) checked, %d constant(s) of the original not found in their function or file'
          % (len(funcs), problems))
    return 0


if __name__ == '__main__':
    sys.exit(main())
