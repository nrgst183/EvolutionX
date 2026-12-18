#!/usr/bin/env python3
"""Runs a fixed session against EvoX's FTP, telnet and debug servers and
writes what they answered, for tools/net_difftest.py to compare between the
original XBE and the rebuilt one.

  python -I tools/net_session.py OUT.txt

The ports come from xemu_boot.py --run (EVOX_FTP_PORT, EVOX_TELNET_PORT,
EVOX_DEBUG_PORT). Everything it writes goes to E:\\difftest on the copy of
the hard disk xemu_boot.py gives xemu, and is removed again.
"""
import os
import socket
import sys
import threading
import time

HOST = '127.0.0.1'
# The guest reaches the host as 10.0.2.2 through xemu's NAT.
GUEST_HOST = '10,0,2,2'
PAYLOAD = b''.join(b'line %04d of the difftest upload\r\n' % i for i in range(300))


class Log:
    def __init__(self):
        self.lines = []

    def section(self, name):
        self.lines.append('')
        self.lines.append('## ' + name)

    def add(self, who, data):
        text = data.decode('latin-1') if isinstance(data, bytes) else data
        for line in text.replace('\r\n', '\n').replace('\r', '\n').split('\n'):
            self.lines.append('%s %s' % (who, line.rstrip()))


def recv_quiet(s, quiet=1.0, limit=15.0, until=None):
    """What arrives until nothing has for `quiet` seconds (or `until` is in it)."""
    data = b''
    end = time.time() + limit
    s.settimeout(quiet)
    while time.time() < end:
        try:
            part = s.recv(65536)
        except (socket.timeout, TimeoutError):
            if data or until is None:
                break
            continue
        except OSError:         # reset: the server is gone
            break
        if not part:
            break
        data += part
        if until is not None and until in data:
            # Give anything right behind it a moment.
            s.settimeout(0.3)
            try:
                while True:
                    part = s.recv(65536)
                    if not part:
                        break
                    data += part
            except (socket.timeout, TimeoutError):
                pass
            break
    return data


def connect(port, seconds=60):
    deadline = time.time() + seconds
    while True:
        try:
            return socket.create_connection((HOST, port), timeout=10)
        except OSError:
            if time.time() > deadline:
                raise
            time.sleep(2)


# ---- FTP ----

class Ftp:
    def __init__(self, log, port):
        self.log = log
        self.s = connect(port)
        self.log.add('<', recv_quiet(self.s, until=b'\r\n'))

    def cmd(self, line, quiet=1.0):
        self.log.add('>', line)
        try:
            self.s.sendall(line.encode('latin-1') + b'\r\n')
        except OSError as e:
            self.log.add('!', 'send: %s' % e.__class__.__name__)
            return b''
        reply = recv_quiet(self.s, quiet=quiet, until=b'\r\n')
        self.log.add('<', reply)
        return reply

    def data(self, line, upload=None):
        """PORT, then a command that uses the data connection."""
        listener = socket.socket()
        listener.bind((HOST, 0))
        listener.listen(1)
        listener.settimeout(20)
        port = listener.getsockname()[1]
        got = {}

        def serve():
            try:
                conn, _ = listener.accept()
            except OSError as e:
                got['error'] = str(e)
                return
            conn.settimeout(20)
            if upload is not None:
                conn.sendall(upload)
                conn.close()
                return
            data = b''
            try:
                while True:
                    part = conn.recv(65536)
                    if not part:
                        break
                    data += part
            except OSError as e:
                got['error'] = str(e)
            conn.close()
            got['data'] = data

        thread = threading.Thread(target=serve)
        thread.start()
        self.cmd('PORT %s,%d,%d' % (GUEST_HOST, port >> 8, port & 0xFF))
        self.log.add('>', line)
        self.s.sendall(line.encode('latin-1') + b'\r\n')
        thread.join(30)
        listener.close()
        reply = recv_quiet(self.s, quiet=2.0, until=b'226')
        self.log.add('<', reply)
        if 'error' in got:
            self.log.add('!', 'data connection: ' + got['error'])
        if 'data' in got:
            self.log.add('D', got['data'])
        return got.get('data')


def ftp_session(log, port):
    # A wrong user or password ends the session (530 ... and the server
    # closes): each try gets a connection of its own.
    log.section('ftp: login')
    ftp = Ftp(log, port)
    ftp.cmd('USER someone')
    log.add('<', recv_quiet(ftp.s))
    ftp.s.close()
    ftp = Ftp(log, port)
    ftp.cmd('USER xbox')
    ftp.cmd('PASS wrong')
    log.add('<', recv_quiet(ftp.s))
    ftp.s.close()
    ftp = Ftp(log, port)
    ftp.cmd('PASS xbox')        # without USER
    ftp.cmd('QUIT')
    log.add('<', recv_quiet(ftp.s))
    ftp.s.close()
    ftp = Ftp(log, port)
    ftp.cmd('USER xbox')
    ftp.cmd('PASS xbox')

    log.section('ftp: basics')
    ftp.cmd('SYST')
    ftp.cmd('PWD')
    ftp.cmd('TYPE I')
    ftp.cmd('TYPE A')
    ftp.cmd('NOOP')
    ftp.cmd('FOO bar')
    ftp.cmd('syst')

    log.section('ftp: drives')
    root = ftp.data('LIST') or b''
    units = [line.split()[-1].decode() for line in root.splitlines()
             if line.split() and line.split()[-1] not in (b'C', b'D', b'E', b'F', b'G', b'X', b'Y', b'Z')]
    log.add('=', 'memory units: %s' % (' '.join(units) or 'none'))
    for letter in units:
        # A file there and back (with tools/xemu_boot.py --xmu).
        ftp.cmd('CWD /%s' % letter)
        ftp.cmd('PWD')
        ftp.data('STOR mu.txt', upload=PAYLOAD[:3000])
        ftp.data('LIST')
        back = ftp.data('RETR mu.txt')
        log.add('=', 'memory unit RETR matches' if back == PAYLOAD[:3000] else 'memory unit RETR differs')
        ftp.cmd('DELE mu.txt')
        ftp.data('LIST')
    ftp.cmd('CWD /E')
    ftp.cmd('PWD')
    ftp.data('LIST')
    ftp.cmd('CWD /Q/nosuchfolder')
    ftp.cmd('PWD')
    ftp.cmd('CWD /')
    ftp.cmd('PWD')
    ftp.cmd('CWD E')
    ftp.cmd('PWD')
    ftp.cmd('CDUP')
    ftp.cmd('PWD')

    log.section('ftp: files')
    ftp.cmd('CWD /E')
    ftp.cmd('RMD difftest')     # left over from an earlier run, if any
    ftp.cmd('MKD difftest')
    ftp.cmd('MKD difftest')
    ftp.cmd('CWD difftest')
    ftp.cmd('PWD')
    ftp.data('STOR upload.txt', upload=PAYLOAD)
    ftp.data('LIST')
    back = ftp.data('RETR upload.txt')
    log.add('=', 'RETR matches the upload' if back == PAYLOAD else 'RETR differs: %r bytes' %
            (None if back is None else len(back)))
    ftp.data('RETR missing.txt')
    ftp.cmd('RNFR upload.txt')
    ftp.cmd('RNTO renamed.txt')
    ftp.cmd('RNFR missing.txt')
    ftp.cmd('RNTO other.txt')
    ftp.data('LIST')
    ftp.cmd('MKD sub')
    ftp.cmd('CWD sub')
    ftp.cmd('PWD')
    ftp.cmd('CDUP')
    ftp.cmd('PWD')
    ftp.cmd('RMD sub')
    ftp.cmd('DELE renamed.txt')
    ftp.cmd('DELE renamed.txt')
    ftp.data('LIST')
    ftp.cmd('CDUP')
    ftp.cmd('RMD difftest')
    ftp.cmd('RMD difftest')

    log.section('ftp: EvoX commands')
    ftp.cmd('HDDINFO', quiet=2.0)
    ftp.cmd('DUMPMEM 80010000 40', quiet=2.0)
    ftp.cmd('DUMPMEM', quiet=2.0)
    ftp.cmd('DUMPHDDSECTOR 0 1', quiet=2.0)
    ftp.cmd('DUMPHDDSECTOR 3 1', quiet=2.0)
    ftp.cmd('EXECUTE', quiet=2.0)
    ftp.cmd('FLASHBIOS', quiet=2.0)
    ftp.cmd('AUTOCONVNAMES')
    ftp.cmd('QUIT')
    log.add('<', recv_quiet(ftp.s))
    ftp.s.close()


# ---- telnet ----

def telnet_session(log, port):
    log.section('telnet')
    s = connect(port)
    log.add('<', recv_quiet(s, until=b'>'))

    def cmd(line, quiet=1.5):
        log.add('>', line)
        s.sendall(line.encode('latin-1') + b'\r')
        log.add('<', recv_quiet(s, quiet=quiet, until=None))

    cmd('foo')
    cmd('')
    cmd('DIR')
    cmd('MEMDUMP')
    cmd('MEMDUMP 80010000 40')
    cmd('memdump 0x80010000,0x20')
    cmd('SMBUSDUMP')
    cmd('SMBUSDUMP 54 4 B')     # the EEPROM's first bytes
    cmd('HDDSECTORDUMP')
    cmd('HDDSECTORDUMP 0 1', quiet=2.5)
    cmd('CDSECTORDUMP')
    cmd('hddinfo', quiet=2.5)
    cmd('smart', quiet=2.5)
    cmd('PCIDUMP', quiet=3.0)
    cmd('IODUMP')
    cmd('"quoted arg" x')
    cmd('EXIT')
    log.add('<', recv_quiet(s))
    s.close()


# ---- debug server (xbdm-like, port 731) ----

def debug_session(log, port):
    log.section('debug server')
    s = connect(port)
    log.add('<', recv_quiet(s, until=b'\r\n'))

    def cmd(line, quiet=1.5, until=None):
        log.add('>', line)
        s.sendall(line.encode('latin-1') + b'\r\n')
        reply = recv_quiet(s, quiet=quiet, until=until)
        log.add('<', reply)
        return reply

    cmd('foo')
    cmd('DRIVELIST')
    cmd('DRIVEFREESPACE NAME="C:\\"')
    cmd('DIRLIST NAME="C:\\"')
    cmd('DIRLIST NAME="E:\\nosuchfolder"')
    cmd('GETFILEATTRIBUTES NAME="E:\\"')
    cmd('GETFILEATTRIBUTES NAME="E:\\nosuchfile"')
    cmd('MKDIR NAME="E:\\difftest2"')
    cmd('MKDIR NAME="E:\\difftest2"')
    # SENDFILE: the reply, then the data.
    log.add('>', 'SENDFILE NAME="E:\\difftest2\\a.txt" LENGTH=%d' % len(PAYLOAD))
    s.sendall(b'SENDFILE NAME="E:\\difftest2\\a.txt" LENGTH=%d\r\n' % len(PAYLOAD))
    log.add('<', recv_quiet(s, quiet=1.0))
    s.sendall(PAYLOAD)
    log.add('<', recv_quiet(s, quiet=2.0))
    cmd('GETFILEATTRIBUTES NAME="E:\\difftest2\\a.txt"')
    reply = cmd('GETFILE NAME="E:\\difftest2\\a.txt"', quiet=2.0)
    log.add('=', 'GETFILE has the upload' if PAYLOAD in reply else 'GETFILE does not have the upload')
    cmd('RENAME NAME="E:\\difftest2\\a.txt" NEWNAME="E:\\difftest2\\b.txt"')
    cmd('DIRLIST NAME="E:\\difftest2"')
    cmd('DELETE NAME="E:\\difftest2\\b.txt"')
    cmd('DELETE NAME="E:\\difftest2" DIR')
    cmd('DIRLIST NAME="E:\\difftest2"')
    cmd('SYSTIME')
    cmd('XBEINFO NAME="D:\\default.xbe"')
    cmd('NOTIFYAT DROP')
    cmd('BYE')
    log.add('<', recv_quiet(s))
    s.close()


def main():
    out = sys.argv[1]
    log = Log()
    for name, session, var in (('ftp', ftp_session, 'EVOX_FTP_PORT'),
                               ('telnet', telnet_session, 'EVOX_TELNET_PORT'),
                               ('debug', debug_session, 'EVOX_DEBUG_PORT')):
        try:
            session(log, int(os.environ[var]))
        except Exception as e:      # keep going: the others may still answer
            log.add('!', '%s session failed: %r' % (name, e))
    with open(out, 'w', encoding='utf-8') as f:
        f.write('\n'.join(log.lines) + '\n')
    print('net_session: wrote %d lines to %s' % (len(log.lines), out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
