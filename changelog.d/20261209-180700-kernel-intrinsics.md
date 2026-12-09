type: Fixed

**The instructions of a kernel give their instruction again**: `x86_in_8` to `x86_in_32`, `x86_out_8` to `x86_out_32`, `x86_rdmsr`, `x86_wrmsr`, `x86_xsetbv`, `x86_read_cr`, `x86_write_cr`, `x86_read_dr`, `x86_write_dr`, `x86_cli`, `x86_sti`, `x86_stac`, `x86_clac`, `x86_invlpg`, `x86_clflush`, `x86_lidt`, `x86_ltr` and `x86_gs_load` compiled to no instruction at all, in both modes; each now gives its instruction, and an untyped constant argument takes the type of its parameter.
