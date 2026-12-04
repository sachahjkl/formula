# Data-driven calling conventions

## Purpose

Calling conventions belong in typed data, not scattered booleans (`is_c_conv`, `is_contextless`, `is_win64`) and duplicated register tables across the checker, codegen, and assembler. One `Abi_Descriptor` record describes how a procedure receives arguments, returns values, preserves registers, passes the implicit context, handles variadic arguments, and exits its frame.

## Design

### Stage 1: Internal `Abi_Descriptor` in the compiler

Every procedure and procedure type carries a single typed `Calling_Convention` enum value, never parallel booleans. The backend resolves `Calling_Convention` to a static `Abi_Descriptor` table entry:

- `architecture`: target ISA (`Architecture :: enum { X86_64 }`, extensible to `Aarch64`).
- `integer_arguments`, `float_arguments`: ordered register sequences (`[MAX_ARGUMENT_REGISTERS]Register` + counts).
- `slot_pairing`: `.Independent` (SysV AMD64: integer and XMM indices advance independently) or `.Shared` (Win64: slot `k` uses integer register `k` or XMM register `k`).
- `integer_returns`, `float_returns`: return register sequences.
- `preserved_registers`: callee-saved register `bit_set` covering both general-purpose and XMM registers.
- `shadow_space`: caller-allocated home space in bytes (`32` on Win64, `0` on SysV).
- `stack_alignment`: required stack alignment at call entry (`16`).
- `aggregate_rule`: `.Power_Of_Two_Or_Indirect` (Win64), `.SysV_Eightbyte` (SysV AMD64 classification of mixed float/integer eightbytes), `.Stack_Block`, or `.Always_Indirect`.
- `indirect_return_mode`: `Indirect_Return_Mode` — `.Hidden_First_Integer_Argument` (consumes slot 0; shifts shared slots on Win64, shifts only integer slots on SysV), `.Dedicated_Register`, or `.None`, plus `indirect_return_in_return_register: bool`.
- `context_mode`: `Context_Mode` — `.Implicit_Register` (`r15` when the call graph uses context) or `.None`.
- `variadic_arguments_rule`: `Variadic_Arguments_Rule` — `.None`, `.SysV_Al_Xmm_Count` (`al = xmm_count`), or `.Win64_Shadow_Mirror` (mirror XMM variadic arguments into paired integer register slots).
- `return_kind`: `Return_Kind` — `.Return`, `.Interrupt_Return`, `.Syscall_Return`, or `.Naked`.

Stage 1 changes no language syntax and emits identical machine code bytes for existing conventions (`"formula"`, `"contextless"`, `"c"`, `"sysv"`, `"win64"`).

### Stage 2: User-defined conventions (`proc #abi(Descriptor)`)

Once Modus or the standard library needs custom conventions (`Preserve_All` for cold error/log/allocator paths, `Modus_Syscall`, `Interrupt`, or VM interpreter conventions pinning `pc`/`sp`/`vm` in `r12`/`r13`/`r14`), expose `abi.Calling_Convention` in `formula:abi` and `proc #abi(Descriptor)` in the language:

- Compile-time evaluation reads the constant `abi.Calling_Convention` record with zero runtime overhead.
- **Structural type identity**: two procedure types with identical canonical `Abi_Descriptor` fields share the same `Type_Id`. Built-in conventions (`"win64"`, `"sysv"`, `"c"`, `"contextless"`, default Formula) are predefined constants of the same struct, so `proc "win64" (...)` and `proc #abi(abi.Win64) (...)` are identical types.
- **Escape hatch**: if a future ABI exceeds the declarative fields (for example custom per-argument placement), a `#run (Signature) -> Call_Plan` callback produces the per-parameter assignment directly without adding a dedicated ABI sub-language.

## Subtle points and day-one invariants

1. **SysV AMD64 mixed aggregates**: passing `{ f32, f32, i64 }` places bytes `0..8` in `xmm0` and bytes `8..16` in `rdi`. Flat slot tables cannot express this; `aggregate_rule = .SysV_Eightbyte` keeps eightbyte classification explicit.
2. **Hidden indirect return interaction with slot pairing**: on Win64 (`slot_pairing = .Shared`), an indirect return consumes slot 0 (`rcx`) and shifts all subsequent integer and floating arguments by one slot. On SysV (`slot_pairing = .Independent`), an indirect return consumes `rdi` without shifting XMM slots.
3. **Variadic arguments**: SysV requires `al` to hold the count of XMM argument registers used; Win64 mirrors floating variadic arguments into their paired integer registers.
4. **Non-standard exits and frames**: interrupts (`iretq`, optional CPU error code on stack), syscalls (`sysretq`), and naked stubs (`return_kind = .Naked`) differ from normal `ret` frames and must be explicit in `Abi_Descriptor`.
5. **Architecture scoping**: register enums belong to a target architecture (`when FORMULA_ARCH == .X86_64`). A convention value is bound to its `architecture` field and rejected on a mismatched target.

## Refused forms

- **Separate hardcoded code paths per convention**: multiplying `if is_win64 ... else if is_sysv ...` branches across checker, IR, and codegen causes silent drift whenever a new convention or target arrives.
- **Stringly-typed ABI names in the backend**: string comparisons belong only at parse time when mapping `"win64"` / `"c"` / `"contextless"` onto predefined `Calling_Convention` values.
- **Custom ABI DSL**: declarative Formula structs plus `#run` cover every real ABI without inventing a second specification language.
