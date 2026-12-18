# IDAPython (headless): write the disassembly of the function at idc.ARGV[1]
# (hex) to build/export/disasm_<addr>.txt, with IDA's names and comments,
# and the decompiler's error if it fails on it.
import os

import ida_auto
import ida_funcs
import ida_hexrays
import ida_lines
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
ida_hexrays.init_hexrays_plugin()
ea = int(idc.ARGV[1], 16)
ROOT = os.path.normpath(os.path.join(os.path.dirname(idc.get_idb_path()), '..', '..'))
out = os.path.join(ROOT, 'build', 'export', 'disasm_%08x.txt' % ea)
with open(out, 'w', encoding='utf-8') as f:
    try:
        f.write(str(ida_hexrays.decompile(ea)) + '\n\n')
    except ida_hexrays.DecompilationFailure as e:
        f.write('// decompile failed: %s\n' % e)
    for item in idautils.FuncItems(ea):
        line = ida_lines.tag_remove(idc.generate_disasm_line(item, 0) or '')
        name = idc.get_name(item)
        if name and item != ea:
            f.write('%s:\n' % name)
        f.write('%08x  %s\n' % (item, line))
ida_pro.qexit(0)
