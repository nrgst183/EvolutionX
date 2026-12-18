# IDAPython (headless): write build/export/callgraph.tsv, one line per call
# edge (caller, callee), between function starts; code references through
# data (vtables, function pointers) are included as "ref" edges.
import os

import ida_auto
import ida_funcs
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
ROOT = os.path.normpath(os.path.join(os.path.dirname(idc.get_idb_path()), '..', '..'))
out = os.path.join(ROOT, 'build', 'export', 'callgraph.tsv')
edges = set()
for ea in idautils.Functions():
    for item in idautils.FuncItems(ea):
        for ref in idautils.CodeRefsFrom(item, 0):
            callee = ida_funcs.get_func(ref)
            if callee and callee.start_ea != ea and callee.start_ea == ref:
                edges.add((ea, ref, 'call'))
        for ref in idautils.DataRefsFrom(item):
            target = ida_funcs.get_func(ref)
            if target and target.start_ea == ref:
                edges.add((ea, ref, 'ref'))
            else:
                # one level through a table of pointers (vtables)
                for i in range(64):
                    p = idc.get_wide_dword(ref + 4 * i)
                    t = ida_funcs.get_func(p)
                    if not t or t.start_ea != p:
                        break
                    edges.add((ea, p, 'ref'))
with open(out, 'w') as f:
    f.write('caller\tcallee\tkind\n')
    for a, b, k in sorted(edges):
        f.write(f'{a:08x}\t{b:08x}\t{k}\n')
ida_pro.qexit(0)
