#!/usr/bin/env python3
"""Which of EvoX's own functions (.text below 0x00026700, and the _text/text
sections) the recovered source accounts for: a function counts as done when
its address appears in src/ (as the // 0x000xxxxx comments do).

  python -I tools/coverage.py [--missing]
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Library code below 0x00026700 that FLIRT didn't name.
LIBRARY = {
    0x000173C0,     # the C++ runtime's `eh vector constructor iterator'
}


def main():
    funcs = []
    for line in open(os.path.join(ROOT, 'build', 'export', 'functions.tsv')).read().splitlines()[1:]:
        addr, size, section, name = line.split('\t')[:4]
        a = int(addr, 16)
        own = ((section == '.text' and a < 0x26700) or section in ('_text', 'text')) and a not in LIBRARY
        if own:
            funcs.append((a, int(size), section, name))
    mentioned = set()
    for root, _, files in os.walk(os.path.join(ROOT, 'src')):
        for f in files:
            text = open(os.path.join(root, f), encoding='utf-8', errors='replace').read()
            for m in re.findall(r'0x([0-9A-Fa-f]{8})', text):
                mentioned.add(int(m, 16))
    done = [f for f in funcs if f[0] in mentioned]
    total = sum(f[1] for f in funcs)
    covered = sum(f[1] for f in done)
    print('functions: %d of %d; bytes: %d of %d (%.0f%%)' % (len(done), len(funcs), covered, total, 100.0 * covered / total))
    if '--missing' in sys.argv:
        for a, size, section, name in funcs:
            if a not in mentioned:
                print('%08x %5d %s %s' % (a, size, section, name))


if __name__ == '__main__':
    main()
