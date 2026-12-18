# IDAPython (headless: idat -A -S"tools/ida_scripts/apply_symbols.py" <db>):
# apply symbols/*.txt names and signatures, then export build/export/functions.tsv
# and print coverage per segment to build/export/coverage.txt.
#
# symbols/*.txt lines: "<hex addr> <name> [data | <C prototype with the name as f>]".
# Later files override earlier ones; names.txt (hand-curated) is applied last.
import os

import ida_auto
import ida_funcs
import ida_name
import ida_pro
import idautils
import idc

ida_auto.auto_wait()

# IDA's own FLIRT signatures for the MSVC runtime (LIBCMT, the EH helpers, the
# STL iostreams): XbSymbolDatabase doesn't cover those. Applied first so the
# symbol files below override them.
idc.plan_to_apply_idasgn('vc32rtf')
ida_auto.auto_wait()

ROOT = os.path.normpath(os.path.join(os.path.dirname(idc.get_idb_path()), '..', '..'))
ORDER = ['xdklib.txt', 'xdk.txt', 'thirdparty.txt', 'names.txt']
IMAGE_LO, IMAGE_HI = 0x10000, idc.get_inf_attr(idc.INF_MAX_EA)

applied = typed = skipped = 0
for fname in ORDER:
    path = os.path.join(ROOT, 'symbols', fname)
    if not os.path.exists(path):
        continue
    for line in open(path, encoding='utf-8'):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        parts = line.split(None, 2)
        ea, name = int(parts[0], 16), parts[1]
        rest = parts[2] if len(parts) > 2 else ''
        if not (IMAGE_LO <= ea < IMAGE_HI):   # struct offsets etc., not addresses
            skipped += 1
            continue
        if rest != 'data' and not ida_funcs.get_func(ea):
            ida_funcs.add_func(ea)
        if ida_name.set_name(ea, name, ida_name.SN_NOWARN | ida_name.SN_NOCHECK | ida_name.SN_FORCE):
            applied += 1
        if rest and rest != 'data':
            proto = rest.replace(' f(', f' {name}(', 1) + ';'
            if idc.SetType(ea, proto):
                typed += 1

ida_auto.auto_wait()

out_dir = os.path.join(ROOT, 'build', 'export')
os.makedirs(out_dir, exist_ok=True)
per_seg = {}
with open(os.path.join(out_dir, 'functions.tsv'), 'w', encoding='utf-8') as f:
    f.write('address\tsize\tsection\tname\tcallers\tcallees\n')
    for ea in idautils.Functions():
        fn = ida_funcs.get_func(ea)
        seg = idc.get_segm_name(ea)
        name = idc.get_func_name(ea)
        callers = len(set(idc.get_func_attr(x, idc.FUNCATTR_START) for x in idautils.CodeRefsTo(ea, 0)))
        callees = set()
        for item in idautils.FuncItems(ea):
            for ref in idautils.CodeRefsFrom(item, 0):
                callee = ida_funcs.get_func(ref)
                if callee and callee.start_ea != ea:
                    callees.add(callee.start_ea)
        f.write(f'{ea:08x}\t{fn.size()}\t{seg}\t{name}\t{callers}\t{len(callees)}\n')
        s = per_seg.setdefault(seg, [0, 0, 0, 0])   # funcs, named, bytes, named bytes
        s[0] += 1
        s[2] += fn.size()
        if not name.startswith(('sub_', 'nullsub_', 'j_sub_')):
            s[1] += 1
            s[3] += fn.size()

with open(os.path.join(out_dir, 'coverage.txt'), 'w') as f:
    f.write(f'applied {applied} names, {typed} prototypes, skipped {skipped} non-address entries\n')
    f.write('segment   funcs  named   bytes   named bytes\n')
    for seg, (n, named, b, nb) in sorted(per_seg.items(), key=lambda kv: -kv[1][2]):
        f.write(f'{seg:8s} {n:6d} {named:6d} {b:7d} {nb:7d} ({100 * nb / max(b, 1):.0f}%)\n')

idc.save_database(idc.get_idb_path(), 0)
ida_pro.qexit(0)
