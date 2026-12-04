type: Added

**User-defined calling conventions (`formula:abi`, `proc #abi(Descriptor)`) and C variadic calls (`#c_vararg`)**: Added `formula:abi` with predefined descriptors (`Formula`, `Contextless`, `SysV`, `Win64`, `C`, `Preserve_All`, `Naked`, `Interrupt`, `Syscall`), structural ABI identity for procedure types, full x86-64 codegen for custom register lists, preserved GPR/XMM sets, and `iretq`/`sysretq`/naked exits, plus `#c_vararg` / `...` calls following SysV (`al = xmm_count`, `f32 -> f64`) and Win64 (shadow register mirroring) rules.
