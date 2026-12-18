#!/usr/bin/env python3
"""Compares EvoX's network servers, original against rebuilt: boots each XBE
in xemu (tools/xemu_boot.py --run), runs the same session against its FTP,
telnet and debug servers (tools/net_session.py), and diffs what they
answered, with clock times and dates masked. Controller 1 has a blank memory
unit (xemu_boot.py --xmu blank), which the FTP session writes a file to.

  python -I tools/net_difftest.py [--original XBE] [--rebuilt XBE] [--out DIR]

Writes original.txt, rebuilt.txt and diff.txt to --out (default
build/difftest). Exit code 0 when they answered the same.
"""
import argparse
import difflib
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INI = ('[Misc]\r\nAutoLaunchGames = No\r\n'
       '[FTP]\r\nEnable = Yes\r\nPassword = xbox\r\n'
       '[Telnet]\r\nEnable = Yes\r\n'
       '[RDTOOLS]\r\nEnable = Yes\r\n')

MASKS = [
    (re.compile(r'\b\d{1,2}:\d{2}(:\d{2})?\b'), 'hh:mm'),                         # times
    (re.compile(r'\b\d{1,2}[-/]\d{1,2}[-/]\d{2,4}\b'), 'dd-mm-yyyy'),             # dates
    (re.compile(r'\b(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) +\d{1,2}( +\d{4})?\b'), 'Mon dd'),
    (re.compile(r'(high|low)=0x[0-9a-fA-F]+'), r'\1=0x...'),                      # SYSTIME
    (re.compile(r'(create|change)(hi|lo)=0x[0-9a-fA-F]+'), r'\1\2=0x...'),        # file times
    (re.compile(r'^> PORT 10,0,2,2,\d+,\d+$'), '> PORT 10,0,2,2,p1,p2'),          # the session's own ports
]


def normalize(lines):
    out = []
    for line in lines:
        for pattern, repl in MASKS:
            line = pattern.sub(repl, line)
        out.append(line)
    return out


def run(xbe, ini, out, boot, xmu):
    cmd = [sys.executable, '-I', os.path.join(ROOT, 'tools', 'xemu_boot.py'), '--xbe', xbe, '--ini', ini,
           '--boot', str(boot)] + (['--xmu', 'blank'] if xmu else []) + ['--run',
           '"%s" -I "%s" "%s"' % (sys.executable, os.path.join(ROOT, 'tools', 'net_session.py'), out)]
    print('booting', os.path.basename(os.path.dirname(xbe)), flush=True)
    return subprocess.run(cmd).returncode


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--original', default=os.path.join(ROOT, 'original', 'evoxdash.xbe'))
    ap.add_argument('--rebuilt', default=os.path.join(ROOT, 'build', 'vs-rxdk', 'Release', 'evoxdash.xbe'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'difftest'))
    ap.add_argument('--boot', type=float, default=40)
    ap.add_argument('--no-xmu', action='store_true', help='no memory unit in controller 1')
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    # Copies, so a build running meanwhile doesn't change what's tested.
    work = tempfile.mkdtemp(prefix='evoxdiff_')
    try:
        ini = os.path.join(work, 'evox.ini')
        with open(ini, 'w', newline='') as f:
            f.write(INI)
        results = {}
        for name, xbe in (('original', args.original), ('rebuilt', args.rebuilt)):
            folder = os.path.join(work, name)
            os.makedirs(folder)
            copy = os.path.join(folder, 'evoxdash.xbe')
            shutil.copy(xbe, copy)
            exe = os.path.splitext(xbe)[0] + '.exe'
            if os.path.exists(exe):
                shutil.copy(exe, os.path.splitext(copy)[0] + '.exe')
            out = os.path.join(args.out, name + '.txt')
            if os.path.exists(out):
                os.remove(out)
            code = run(copy, ini, out, args.boot, not args.no_xmu)
            if not os.path.exists(out):
                sys.exit('%s: no session transcript (xemu_boot exit %s)' % (name, code))
            with open(out, encoding='utf-8') as f:
                results[name] = normalize(f.read().splitlines())
    finally:
        shutil.rmtree(work, ignore_errors=True)

    diff = list(difflib.unified_diff(results['original'], results['rebuilt'], 'original', 'rebuilt', lineterm='', n=2))
    with open(os.path.join(args.out, 'diff.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(diff) + '\n')
    if diff:
        print('\n'.join(diff))
        print('\n==== DIFFERENT (%d diff lines; %s)' % (len(diff), os.path.join(args.out, 'diff.txt')))
        return 1
    print('==== SAME')
    return 0


if __name__ == '__main__':
    sys.exit(main())
