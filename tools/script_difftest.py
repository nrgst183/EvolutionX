#!/usr/bin/env python3
"""Compares EvoX's [Action_xx] scripts, original against rebuilt: each XBE
boots with a menu holding one script item, the script is run through the UI
(tools/xemu_boot.py --ui: the item, then Yes on "Continue ?"), and what it
left on E: (its log, copied and renamed files) is read back over FTP and
diffed.

  python -I tools/script_difftest.py [--original XBE] [--rebuilt XBE] [--out DIR]

The script copies from the disc (D:, CDROM0: and Q:-relative paths), copies
a folder, renames, and writes a log. It all goes to E:\\st_* on xemu_boot's
copy of the hard disk, and is deleted afterwards. (A log through an NT path,
\\Device\\Harddisk0\\..., opens in neither: XAPI's CreateFile, which the
original's fopen used, doesn't take NT paths.)
"""
import argparse
import difflib
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))

INI = r'''[Misc]
AutoLaunchGames = No

[Menu]

Section "Root"
{
	Item "Run the script",@210
	Item "Reboot",ID_Quick_Reboot
}

[Action_10]

LogFile = "e:\st.log"
Info "difftest"
copy "d:\stdir\one.txt" "e:\st_one.txt"
copy "CDROM0:\stdir\two.txt" "e:\st_two.txt"
copy "\stdir\one.txt" "e:\st_q.txt"
rename "e:\st_one.txt" "e:\st_renamed.txt"
rename "e:\st_missing.txt" "e:\st_never.txt"
copy "d:\stdir\" "e:\st_dir\"
copy "d:\nosuchfile.txt" "e:\st_none.txt"
'''

UI = '''wait 3
press A
wait 2
press LEFT
wait 0.8
press A
wait 8
shot script_done
'''

FILES = ['st.log', 'st_renamed.txt', 'st_two.txt', 'st_q.txt', 'st_never.txt', 'st_none.txt', 'st_one.txt']


def session(out):
    """Run by xemu_boot.py --run: reads E:'s st_* files back, then deletes them."""
    from net_session import Ftp, Log, recv_quiet
    log = Log()
    log.section('ftp')
    ftp = Ftp(log, int(os.environ['EVOX_FTP_PORT']))
    ftp.cmd('USER xbox')
    ftp.cmd('PASS xbox')
    ftp.cmd('CWD /E')
    listing = ftp.data('LIST') or b''
    log.add('=', 'st_ entries: ' + ' '.join(sorted(l.split()[-1].decode('latin-1') for l in listing.splitlines()
                                                    if b' st' in l)))
    for name in FILES:
        data = ftp.data('RETR ' + name)
        if data:
            log.add('=', '%s: %d bytes, md5 %s' % (name, len(data), hashlib.md5(data).hexdigest()))
            if name == 'st.log':
                log.add('L', data)
    ftp.cmd('CWD /E/st_dir')
    ftp.data('LIST')
    for name in ('one.txt', 'two.txt'):
        data = ftp.data('RETR ' + name)
        log.add('=', 'st_dir/%s: %s' % (name, hashlib.md5(data).hexdigest() if data else 'missing'))
        ftp.cmd('DELE ' + name)
    ftp.cmd('CWD /E')
    ftp.cmd('RMD st_dir')
    for name in FILES:
        ftp.cmd('DELE ' + name)
    ftp.cmd('QUIT')
    log.add('<', recv_quiet(ftp.s))
    with open(out, 'w', encoding='utf-8') as f:
        f.write('\n'.join(log.lines) + '\n')
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--original', default=os.path.join(ROOT, 'original', 'evoxdash.xbe'))
    ap.add_argument('--rebuilt', default=os.path.join(ROOT, 'build', 'vs-rxdk', 'Release', 'evoxdash.xbe'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'scriptdiff'))
    ap.add_argument('--boot', type=float, default=35)
    ap.add_argument('--session', metavar='OUT', help=argparse.SUPPRESS)
    args = ap.parse_args()
    if args.session:
        return session(args.session)

    os.makedirs(args.out, exist_ok=True)
    work = tempfile.mkdtemp(prefix='evoxscript_')
    results = {}
    try:
        ini = os.path.join(work, 'evox.ini')
        with open(ini, 'w', newline='') as f:
            f.write(INI.replace('\n', '\r\n'))
        ui = os.path.join(work, 'ui.txt')
        with open(ui, 'w') as f:
            f.write(UI)
        stdir = os.path.join(work, 'stdir')
        os.makedirs(stdir)
        with open(os.path.join(stdir, 'one.txt'), 'wb') as f:
            f.write(b'one\r\n' * 100)
        with open(os.path.join(stdir, 'two.txt'), 'wb') as f:
            f.write(b'two\r\n' * 1000)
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
            print('booting', name, flush=True)
            run = '"%s" -I "%s" --session "%s"' % (sys.executable, os.path.abspath(__file__), out)
            subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'xemu_boot.py'), '--xbe', copy,
                            '--ini', ini, '--copy', stdir, '--boot', str(args.boot), '--ui', ui,
                            '--ui-out', os.path.join(args.out, name), '--run', run])
            if not os.path.exists(out):
                sys.exit('%s: no transcript' % name)
            from net_difftest import normalize
            with open(out, encoding='utf-8') as f:
                results[name] = normalize(f.read().splitlines())
    finally:
        shutil.rmtree(work, ignore_errors=True)
    diff = list(difflib.unified_diff(results['original'], results['rebuilt'], 'original', 'rebuilt', lineterm=''))
    print('\n'.join(diff) if diff else '==== SAME')
    return 1 if diff else 0


if __name__ == '__main__':
    sys.exit(main())
