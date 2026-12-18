# IDAPython (run headless via idat -S): wait for auto-analysis, then write a
# short summary of the database to build/ida_summary.txt.
import os

import ida_auto
import ida_funcs
import ida_hexrays
import ida_loader
import ida_nalt
import ida_pro
import idautils
import idc

ida_auto.auto_wait()
out = os.path.join(os.path.dirname(idc.get_idb_path()), 'ida_summary.txt')
with open(out, 'w') as f:
    f.write(f'loader: {ida_loader.get_file_type_name()}\n')
    f.write(f'entry: {idc.get_inf_attr(idc.INF_START_IP):#x}\n')
    funcs = list(idautils.Functions())
    named = [ea for ea in funcs if not idc.get_func_name(ea).startswith('sub_')]
    f.write(f'functions: {len(funcs)} ({len(named)} named)\n')
    for seg in idautils.Segments():
        f.write(f'segment {idc.get_segm_name(seg):8s} {seg:#x}-{idc.get_segm_end(seg):#x}\n')
    imports = []
    for i in range(ida_nalt.get_import_module_qty()):
        ida_nalt.enum_import_names(i, lambda ea, name, ordinal: imports.append((ea, name, ordinal)) or True)
    f.write(f'imports: {len(imports)}\n')
    for ea, name, ordinal in imports[:10]:
        f.write(f'  {ea:#x} {name} {ordinal}\n')
    f.write(f'hexrays: {ida_hexrays.init_hexrays_plugin()}\n')
    try:
        f.write(str(ida_hexrays.decompile(idc.get_inf_attr(idc.INF_START_IP)))[:1500] + '\n')
    except Exception as e:
        f.write(f'decompile failed: {e}\n')
ida_pro.qexit(0)
