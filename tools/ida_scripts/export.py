# IDAPython (headless): export Hex-Rays output and string references.
#   build/export/decomp/<segment>.c  every function in the segment, address-ordered
#   build/export/strings.tsv         string address, referencing functions, text
# Library segments (D3D, D3DX, XGRPH, XNET, XPP) are skipped: they're linked, not rewritten.
import os

import ida_auto
import ida_funcs
import ida_hexrays
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
ida_hexrays.init_hexrays_plugin()

ROOT = os.path.normpath(os.path.join(os.path.dirname(idc.get_idb_path()), '..', '..'))
OUT = os.path.join(ROOT, 'build', 'export')
SKIP = {'D3D', 'D3DX', 'XGRPH', 'XNET', 'XPP'}
os.makedirs(os.path.join(OUT, 'decomp'), exist_ok=True)

files = {}
failed = 0
for ea in idautils.Functions():
    seg = idc.get_segm_name(ea)
    if seg in SKIP:
        continue
    f = files.get(seg)
    if f is None:
        # '.text' -> text.c; the small 'text' and '_text' sections -> seg_text.c, seg__text.c
        name = seg[1:] if seg.startswith('.') else 'seg_' + seg
        f = files[seg] = open(os.path.join(OUT, 'decomp', name + '.c'), 'w', encoding='utf-8')
    fn = ida_funcs.get_func(ea)
    f.write(f'// ==== {ea:08x} size {fn.size():#x} {idc.get_func_name(ea)}\n')
    try:
        f.write(str(ida_hexrays.decompile(ea)) + '\n\n')
    except Exception as e:
        failed += 1
        f.write(f'// decompile failed: {e}\n\n')
for f in files.values():
    f.close()

with open(os.path.join(OUT, 'strings.tsv'), 'w', encoding='utf-8') as f:
    f.write('address\tfunctions\ttext\n')
    for s in idautils.Strings():
        users = sorted({idc.get_func_attr(r.frm, idc.FUNCATTR_START) for r in idautils.XrefsTo(s.ea)} - {idc.BADADDR})
        text = str(s).replace('\t', '\\t').replace('\n', '\\n').replace('\r', '\\r')
        f.write(f'{s.ea:08x}\t{",".join(f"{u:08x}" for u in users)}\t{text}\n')

with open(os.path.join(OUT, 'export.log'), 'w') as f:
    f.write(f'decompile failures: {failed}\n')
ida_pro.qexit(0)
