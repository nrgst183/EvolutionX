# IDAPython (headless), for an in-game module image (tools/ell_image.py; see
# docs/INGAME.md for the command line): names the kernel imports, marks the
# relocated DWORDs as offsets, starts code at every relocated pointer into
# the code that isn't data, then writes the Hex-Rays output and strings
# next to the image:
#   <image>.c, <image>.strings.tsv, <image>.functions.tsv
import os

import ida_auto
import ida_bytes
import ida_funcs
import ida_hexrays
import ida_pro
import ida_segment
import idautils
import idc

ida_auto.auto_wait()
image = idc.get_input_file_path()
info = {}
relocs = []
imports = []
for line in open(image + '.txt').read().splitlines():
    parts = line.split()
    if parts[0] == 'reloc':
        relocs.append(int(parts[1], 16))
    elif parts[0] == 'import':
        imports.append((int(parts[1], 16), parts[2]))
    else:
        info[parts[0]] = int(parts[1], 16)

seg = ida_segment.getseg(info['base'])
start, end = seg.start_ea, seg.end_ea
for a, name in imports:
    ida_bytes.create_dword(a, 4)
    idc.set_name(a, '__imp_' + name, idc.SN_NOWARN)
ida_auto.auto_wait()


def in_code(ea):
    return ida_bytes.is_code(ida_bytes.get_flags(ida_bytes.get_item_head(ea)))


# Relocated DWORDs outside instructions are pointers (the instructions' own
# are operands IDA resolves); those into code that isn't a function yet are
# function pointers (callbacks, thread routines, hook targets). Repeat while
# new code turns up.
for _ in range(4):
    added = 0
    for r in relocs:
        if in_code(r):
            continue
        ida_bytes.create_dword(r, 4)
        idc.op_plain_offset(r, 0, 0)
        target = ida_bytes.get_dword(r)
        if start <= target < end and ida_funcs.get_func(target) is None and not in_code(target):
            if idc.create_insn(target) and ida_funcs.add_func(target):
                added += 1
    ida_auto.auto_wait()
    if not added:
        break

ida_hexrays.init_hexrays_plugin()
failed = 0
with open(image + '.c', 'w', encoding='utf-8') as f:
    for ea in idautils.Functions():
        fn = ida_funcs.get_func(ea)
        f.write(f'// ==== {ea:08x} size {fn.size():#x} {idc.get_func_name(ea)}\n')
        try:
            f.write(str(ida_hexrays.decompile(ea)) + '\n\n')
        except Exception as e:
            failed += 1
            f.write(f'// decompile failed: {e}\n\n')
with open(image + '.functions.tsv', 'w') as f:
    f.write('address\tsize\tname\n')
    for ea in idautils.Functions():
        f.write(f'{ea:08x}\t{ida_funcs.get_func(ea).size()}\t{idc.get_func_name(ea)}\n')
with open(image + '.strings.tsv', 'w', encoding='utf-8') as f:
    f.write('address\tfunctions\ttext\n')
    for s in idautils.Strings():
        users = sorted({idc.get_func_attr(r.frm, idc.FUNCATTR_START) for r in idautils.XrefsTo(s.ea)} - {idc.BADADDR})
        text = str(s).replace('\t', '\\t').replace('\n', '\\n').replace('\r', '\\r')
        f.write(f'{s.ea:08x}\t{",".join(f"{u:08x}" for u in users)}\t{text}\n')
with open(image + '.log', 'w') as f:
    f.write(f'functions: {len(list(idautils.Functions()))}, decompile failures: {failed}\n')
ida_pro.qexit(0)
