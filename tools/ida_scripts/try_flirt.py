# IDAPython (headless): apply FLIRT signature files given in idc.ARGV[1:] and
# report how many functions each named, to build/export/flirt.txt.
# The database is not saved, so this only measures; apply_symbols.py does the real naming.
import os

import ida_auto
import ida_funcs
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
out = os.path.join(os.path.dirname(idc.get_idb_path()), '..', 'export', 'flirt.txt')


def named():
    return {ea for ea in idautils.Functions() if not idc.get_func_name(ea).startswith(('sub_', 'nullsub_'))}


with open(out, 'w') as f:
    for sig in idc.ARGV[1:]:
        before = named()
        idc.plan_to_apply_idasgn(sig)
        ida_auto.auto_wait()
        new = sorted(named() - before)
        f.write(f'{sig}: {len(new)} new names\n')
        for ea in new:
            f.write(f'  {ea:08x} {idc.get_segm_name(ea):6s} {idc.get_func_name(ea)}\n')
ida_pro.qexit(0)
