# IDAPython (headless): write every function's name (IDA's, FLIRT's and the
# applied symbols) to build/export/names.tsv.
import os

import ida_auto
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
ROOT = os.path.normpath(os.path.join(os.path.dirname(idc.get_idb_path()), '..', '..'))
with open(os.path.join(ROOT, 'build', 'export', 'names.tsv'), 'w') as f:
    for ea in idautils.Functions():
        name = idc.get_func_name(ea)
        if not name.startswith(('sub_', 'nullsub_', 'j_sub_')):
            f.write('%08x\t%s\n' % (ea, name))
ida_pro.qexit(0)
