#!/usr/bin/env python3
"""Compile source files on their own with RXDK's clang and the project's
flags (as rxdk/EvoX-Xbox.vcxproj passes them), to check they build. Objects go
to a temporary folder, so this can run while MSBuild or other copies run.

  python -I tools/compile_one.py src/net/Ftp.cpp [more.cpp ...]

Exit code 0 if all compiled. (Linking still needs the MSBuild build.)
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RXDK = os.environ.get('RXDK', r'C:\ProgramData\RXDK')
CLANG = os.path.join(RXDK, 'llvm', 'xbox-windows-x64', 'bin', 'clang++.exe')

FLAGS = [
    '-target', 'i686-pc-windows-gnu', '-march=pentium3', '-c', '-ffreestanding', '-fno-stack-protector',
    '-fms-extensions', '-fms-compatibility', '-fms-compatibility-version=19.44', '-nostdinc', '-mlong-double-64',
    '-D_XBOX', '-DXBOX', '-fno-builtin', '-femulated-tls', '-fno-sanitize=undefined', '-Wno-c++11-narrowing',
    '-Wno-address-of-temporary', '-Wno-ignored-pragma-intrinsic', '-Wno-multichar', '-Wno-unused-command-line-argument',
    '-Wno-deprecated-enum-enum-conversion',
    '-isystem', os.path.join(RXDK, 'llvm', 'xbox-windows-x64', 'lib', 'clang', '24', 'include'),
    '-I', os.path.join(RXDK, 'sdk', 'include', 'c++', 'v1'), '-I', os.path.join(RXDK, 'sdk', 'include'),
    '-I', os.path.join(ROOT, 'src'), '-I', os.path.join(ROOT, 'xbox', 'rxdk'),
    '-Wall', '-fomit-frame-pointer', '-ffunction-sections', '-fdata-sections', '-frtti', '-std=c++17',
    '-DEVOX_RXDK', '-DNDEBUG', '-x', 'c++', '-include', 'picolibc.h', '-Os', '-fcheck-new', '-fno-strict-aliasing',
    '-fwrapv', '-fno-delete-null-pointer-checks', '-Wno-unknown-pragmas', '-Wno-microsoft-cast', '-Wno-missing-braces',
    '-Wno-writable-strings', '-Wno-pragma-pack', '-U_WIN32', '-U__MINGW32__', '-D_GNU_SOURCE',
    '-D_LIBCPP_ENABLE_CXX17_REMOVED_AUTO_PTR',
]


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    failed = 0
    out = tempfile.mkdtemp(prefix='evoxcc_')
    for source in sys.argv[1:]:
        obj = os.path.join(out, os.path.basename(source) + '.o')
        result = subprocess.run([CLANG] + FLAGS + ['-o', obj, source], cwd=ROOT)
        if result.returncode != 0:
            failed += 1
        print('%s: %s' % (source, 'ok' if result.returncode == 0 else 'FAILED'))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
