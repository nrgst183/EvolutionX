#!/usr/bin/env python3
"""Writes the .vcxproj.filters files, so Visual Studio shows the source
folders (src/app, src/net, xbox/win32, ...) as folders. The projects take
their sources by wildcard; rerun this after adding or moving files.

  python -I tools/gen_vs_filters.py
"""
import glob
import os
import uuid

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Project: the folders (relative to the repository) whose files it shows,
# as (pattern, item type).
PROJECTS = {
    'rxdk/EvoX-Xbox.vcxproj': [
        ('src/**/*.cpp', 'ClCompile'), ('src/**/*.h', 'ClInclude'), ('src/**/*.inc', 'None'),
        ('xbox/*.cpp', 'ClCompile'),
        ('ingame/*.cpp', 'None'), ('ingame/*.h', 'None'),
    ],
    'win32/EvoX-Windows.vcxproj': [
        ('src/**/*.cpp', 'ClCompile'), ('src/**/*.h', 'ClInclude'), ('src/**/*.inc', 'None'),
        ('xbox/win32/*.cpp', 'ClCompile'), ('xbox/win32/*.h', 'ClInclude'), ('xbox/win32/*.inc', 'None'),
        ('xbox/win32/include/*.h', 'ClInclude'), ('xbox/win32/*.rc', 'ResourceCompile'),
    ],
}


def filter_guid(name):
    return '{%s}' % str(uuid.uuid5(uuid.NAMESPACE_URL, 'evox-decomp/filter/' + name)).upper()


def write(project, patterns):
    project_dir = os.path.dirname(os.path.join(ROOT, project))
    items = []
    for pattern, kind in patterns:
        for path in sorted(glob.glob(os.path.join(ROOT, pattern), recursive=True)):
            rel = os.path.relpath(path, ROOT).replace('/', '\\')
            folder = os.path.dirname(rel)
            include = os.path.relpath(path, project_dir).replace('/', '\\')
            items.append((kind, include, folder))
    folders = set()
    for _, _, folder in items:
        parts = folder.split('\\')
        for i in range(1, len(parts) + 1):
            folders.add('\\'.join(parts[:i]))
    lines = ['<?xml version="1.0" encoding="utf-8"?>',
             '<!-- Written by tools/gen_vs_filters.py: rerun it rather than editing. -->',
             '<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">',
             '  <ItemGroup>']
    for folder in sorted(folders):
        lines += ['    <Filter Include="%s">' % folder,
                  '      <UniqueIdentifier>%s</UniqueIdentifier>' % filter_guid(folder),
                  '    </Filter>']
    lines += ['  </ItemGroup>', '  <ItemGroup>']
    for kind, include, folder in items:
        lines += ['    <%s Include="%s">' % (kind, include),
                  '      <Filter>%s</Filter>' % folder,
                  '    </%s>' % kind]
    lines += ['  </ItemGroup>', '</Project>', '']
    out = os.path.join(ROOT, project + '.filters')
    with open(out, 'w', encoding='utf-8-sig', newline='\r\n') as f:
        f.write('\n'.join(lines))
    print('%s: %d files in %d folders' % (os.path.relpath(out, ROOT), len(items), len(folders)))


def main():
    for project, patterns in PROJECTS.items():
        write(project, patterns)


if __name__ == '__main__':
    main()
