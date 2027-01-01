# Data-driven calling conventions

## Purpose

Calling conventions belong in typed data, not scattered booleans (`is_c_conv`, `is_contextless`, `is_win64`) and duplicated register tables across the checker, codegen, and assembler. One `Abi_Descriptor` record describes how a procedure receives arguments, returns values, preserves registers, passes the implicit context, handles variadic arguments, and exits its frame.

## Design

The [ARM64 ABI classifier](../infrastructure/darwin.md) lives in the checker. The checker validates Apple layouts with the same classification that the selector uses for arguments and results.
Both preserve a homogeneous aggregate of short vectors in the vector bank.
The Darwin C convention selects stack slots for unnamed arguments. A fixed Objective-C prototype keeps its named arguments in registers.

### Stage 1: Internal `Abi_Descriptor` in the compiler

Every procedure and procedure type carries a single typed `Calling_Convention` enum value, never parallel booleans. The backend resolves `Calling_Convention` to a static `Abi_Descriptor` table entry:

- `architecture`: target ISA (`Architecture :: enum { X86_64, Aarch64 }`). The registers of both share one enumeration (`Abi_Register`, `abi.Register`): rax to r15 are 0 to 15, xmm0 to xmm15 and v0 to v15 are 16 to 31, x0 to x30 are 32 to 62, so the set of preserved registers holds 64 bits.
- `integer_arguments`, `float_arguments`: ordered register sequences (`[MAX_ARGUMENT_REGISTERS]Register` + counts).
- `slot_pairing`: `.Independent` (SysV AMD64: integer and XMM indices advance independently) or `.Shared` (Win64: slot `k` uses integer register `k` or XMM register `k`).
- `integer_returns`, `float_returns`: return register sequences.
- `preserved_registers`: callee-saved register `bit_set` covering both general-purpose and XMM registers.
- `shadow_space`: caller-allocated home space in bytes (`32` on Win64, `0` on SysV).
- `stack_alignment`: required alignment of the stack pointer immediately before the call. AMD64 provides at least 16 bytes.
  A call that needs 32 or 64 bytes must align its outgoing block even when all arguments fit in registers.
  The caller restores the exact stack pointer after reading results. The stack budget includes the largest possible alignment adjustment.
  All three argument layouts use this rule. The incoming alignment of the caller alone gives no stronger guarantee.
  Windows and Modus grow the stack one page at a time. Probe outgoing blocks like local frames before the first argument store.
  A large aggregate from global storage can cross several guard pages even when the caller has no local arrays.
- An indirect call needs its target until the last argument is in place. Exclude the dedicated result address, all argument registers and the variadic count.
  If they occupy every available scratch register, call through a saved address in the outgoing block.
  Choosing a busy register on exhaustion can turn the callee address into the destination of a result store.
- `aggregate_rule`: `.Power_Of_Two_Or_Indirect` (Win64), `.SysV_Eightbyte` (SysV AMD64 classification of mixed float/integer eightbytes), `.Stack_Block`, `.Always_Indirect`, or `.Aapcs64` (a homogeneous aggregate of up to 4 floats in the float registers, another composite of at most 16 bytes in up to two integer registers, a larger one by the address of a copy).
- `indirect_return_mode`: `Indirect_Return_Mode` — `.Hidden_First_Integer_Argument` (consumes slot 0; shifts shared slots on Win64, shifts only integer slots on SysV), `.Dedicated_Register`, or `.None`, plus `indirect_return_in_return_register: bool`.
- `context_mode`: `Context_Mode` — `.Implicit_Register` (`r15` when the call graph uses context) or `.None`.
- `variadic_arguments_rule`: `Variadic_Arguments_Rule` — `.None`, `.SysV_Al_Xmm_Count` (`al = xmm_count`), or `.Win64_Shadow_Mirror` (mirror XMM variadic arguments into paired integer register slots).
- `return_kind`: `Return_Kind` — `.Return`, `.Interrupt_Return`, `.Syscall_Return`, or `.Naked`.

Stage 1 changes no language syntax and emits identical machine code bytes for existing conventions (`"formula"`, `"contextless"`, `"c"`, `"sysv"`, `"win64"`).

### Stage 2: User-defined conventions (`proc #abi(Descriptor)`)

Once Modus or the standard library needs custom conventions (`Preserve_All` for cold error/log/allocator paths, `Modus_Syscall`, `Interrupt`, or VM interpreter conventions pinning `pc`/`sp`/`vm` in `r12`/`r13`/`r14`), expose `abi.Calling_Convention` in `std:sys/abi` and `proc #abi(Descriptor)` in the language:

- Compile-time evaluation reads the constant `abi.Calling_Convention` record with zero runtime overhead.
- **Structural type identity**: two procedure types with identical canonical `Abi_Descriptor` fields share the same `Type_Id`. Built-in conventions (`"win64"`, `"sysv"`, `"c"`, `"contextless"`, default Formula) are predefined constants of the same struct, so `proc "win64" (...)` and `proc #abi(abi.Win64) (...)` are identical types.
- **Escape hatch**: if a future ABI exceeds the declarative fields (for example custom per-argument placement), a `#run (Signature) -> Call_Plan` callback produces the per-parameter assignment directly without adding a dedicated ABI sub-language.

The checker interns the built-in conventions once per target. Several conventions can share one descriptor, so an enum value cannot serve as its ID.
Size the descriptor table from the distinct conventions in the program. Keep a published prefix valid when the table grows.
A worker can read an existing ID. If it needs a new descriptor, retry the body on the coordinator in source order.
The calling convention at index zero is valid. A failed allocation must stop checking before a different type takes that convention.

## Check the register lists and the signature separately

The checker rejects a repeated register within one list. Two live arguments or two parts of one result cannot share a register.
An argument and a result can use the same register. The argument dies before the result arrives.
A result register can also appear in the preserved set. The result takes precedence at the return.

On AMD64, the implicit context occupies `r15`. A convention that receives this context cannot also assign `r15` to an operand.
If a call can overwrite `r15`, save the caller's context before placing the arguments. Restore it after reading all results.
This applies even when the callee takes no context. A leaf procedure can allocate the register for an ordinary value.
The preserved set alone cannot describe this risk. The argument moves at the call can also overwrite the context.

The result type determines whether the caller supplies storage. Use one classification for the signature, the call and the procedure.
Keep the classification independent of the instruction encoding. The selector still owns the register numbers and the stack layout.
The IR represents aggregate destinations as addresses even for a result that crosses the call in registers.
A machine-specific IR representation makes the interpreter depend on the target.

For a native C result, the ABI lets a callee assume that an indirect result address meets the type's alignment.
A field of a packed literal can have a smaller alignment, even at offset zero inside another packed field.
Forward an aligned slot. If the IR cannot prove the alignment, give the callee a separate slot and transfer the result after the call.
Use the same decision for a direct call, a procedure value and a closure adapter. A register result exposes no address to the callee.
Use the canonical descriptor to recognize Formula calls. A `#abi(abi.C)` signature has no string convention.
Contextless remains distinct even when its registers match C. This decision does not change how a read-only parameter passes on.

The calling convention alone cannot make a Formula result independent of its address.
A result with [relative storage](data_oriented_constructs.md) needs its final destination even with C registers.
An opaque procedure value can refer to a Formula body. Its type must give the same rule as a direct call.
Use integer fields for a native C record that transports raw offsets. A `#rel` field asks the producer to encode a Formula address in place.
A C compiler can assume an aligned result address and select aligned stores. A packed Formula field need not satisfy that assumption.
Matching the size and offsets of the two records does not make an integer field interchangeable with a relative pointer at this boundary.

An unnamed C argument of type `i128` or `u128` keeps both words. The IR marks its argument slot so the selector can distinguish its address from an ordinary pointer argument. The slot holds a separate 16-byte copy, aligned to 16 bytes.
The marked slot belongs to a single call argument and stays in memory. When inlining clones the slot and the call, it copies the slot flags with its size and alignment.
SysV AMD64 classifies the value as two INTEGER eightbytes, like a fixed 128-bit integer. If fewer than two integer registers remain, pass the whole value on the stack at a 16-byte boundary. A later scalar can still use the remaining integer register.
Darwin arm64 passes the whole value on the stack at a 16-byte boundary. Unnamed arguments use no registers on this ABI.
Win64 passes the address of the aligned copy in one shared argument slot. This matches the C compiler extension that provides `__int128` and follows the Win64 rule for arguments larger than eight bytes.
Use these layouts only for descriptors that select the corresponding variadic and aggregate rules. Other targets and conventions report unsupported arguments during checking.
Keep default promotions for narrow integers and floats. An untyped integer must fit in the default type `int`; a wide C argument requires a typed value.

- A procedure with no result needs no result register. An empty aggregate has no bytes to deliver.
- A direct scalar needs a register of its class. Unused array entries in the descriptor have no meaning.
- A direct aggregate needs registers for all its parts. If the result needs memory, `.None` cannot carry it.
  A 24-byte result once reached a 16-byte temporary because the selector treated an impossible result as an empty aggregate.
- `.Hidden_First_Integer_Argument` needs its first integer register only for an indirect result.
  On AMD64 the stack block uses `.Dedicated_Register` for indirect results, including scalars.
  The two layouts with argument registers implement the hidden first argument. Reject a dedicated result pointer in those layouts.
  AAPCS64 has its own rule for the dedicated register.
- A shared slot uses the integer list to determine the boundary between registers and the stack.
  Only a floating-point parameter in a register slot needs the corresponding entry in the float list.
  Count the hidden first argument before checking this slot. A floating-point parameter on the stack needs no float register.
- For a variadic call, the vector count in `al` and an integer argument in `rax` overlap.
  The Windows mirror needs both registers of each variadic register slot.

Check concrete signatures after their result layouts are known. A forward reference to a record with an unfinished layout is not an empty result.
Keep the source of a refusal with its signature. An invalid convention must fail before the selector can write an image.
Resolve an explicit convention in the instance's scope, including for a nested or polymorphic `#expand`.
Expansion removes the call instruction. It cannot change the declared parameter and result contract or select a different variadic rule.
For a closure, account for the environment argument before assigning shared slots.
Keep one diagnostic per offending declaration and field, even when the procedure type also supplies the closure's entry signature.

A `compiles` probe owns the signature checks it starts. Finish these checks within the probe, even inside another record's layout.
An invalid recursive signature makes the probe false. Leaving the probe must neither consume enclosing checks nor publish a deferred diagnostic.
If a record layout fails after queuing a callback, its signature cannot restart that layout in the same probe.
Each retry queues the callback again before reaching the invalid field.
An ordinary use after the probe still gets its own check.
The enclosing layout can already own an instance when the probe first resolves one of its fields.
The signature of that field belongs to the instance. Its allocation time alone cannot identify its owner.
If the field depends on the active layout, the probe cannot decide its validity.
Keep the field available for ordinary validation when the layout finishes. A valid callback must remain callable.
An impossible result must still report the original error at the field, even when the probe used an interface constraint.

An adapter for a procedure value calls that value with its own signature. Its closure entry takes the hidden environment argument.
The thunk builder checks both the actual forwarded signature and the hidden entry signature before publishing a thunk.
It owns the same check for casts, scalar array fills and projected multiple results. Report a refusal at the conversion.
The hidden argument can move a floating-point parameter out of a shared register slot. The two calls need separate validation.
An explicit conversion can bridge two calling conventions when their contexts agree and the adapter can forward the signature.
The existing static adapter for a known contextless procedure can supply the Formula closure entry check.
An adapter forwards the declared arguments and results. It cannot forward an open C variadic list or change the ABI of an existing closure.
Key a dynamic thunk by its closure type and the checked procedure type of its operand. For a static thunk, also keep the concrete procedure.
Keep thunks out of the source name index. A probe can discard them with its temporary symbols.
Interning a synthetic type cannot certify a later source signature. A missing field token affects the position of a diagnostic, never its verdict.

The two eightbytes bound the number of bytes, not the depth of a record or the number of paths to a field.
A chain of 80,000 named records can wrap one integer. A raw union can repeat both paths to the same nested record at each level.
Walk pending parts explicitly. For overlapping storage, merge each type at a given byte offset once per classification.
The offset matters: the same field type can contribute to different eightbytes or violate alignment at only one position.
Do not store the walk in the checked program. Workers can classify different calls at the same time.
If the walk runs out of storage, report the refusal. Passing the value in memory instead changes the calling convention.

## Selection in the IR

The selector (`src/backend/amd64/select.fm`) reads the descriptor of the procedure and of each callee; no code path names a convention. It emits each descriptor that the checker accepts.

For independent argument slots, align the address after the home space. Stack slot zero starts at `rsp + shadow_space`.
An eight-byte home area reverses the parity of the slots. Ignoring it misaligns a 16-byte aggregate and can reject a block that fits.

With no argument registers, the caller reserves `shadow_space` at the start of the stack block, even with no arguments.
The callee can write there without changing an argument. Named inputs in Formula procedures and `#asm` start after this space, at `rbp + 16 + shadow_space`.
The caller puts result storage and any saved call target after the argument slots. The home space counts toward the stack frame limit.

- **Three forms of arguments.** No argument register: the stack block. `.Shared` pairing: slot `k` is integer register `k` or float register `k`, then the stack after the shadow space; an aggregate passes by value only under `.Power_Of_Two_Or_Indirect`. `.Independent` pairing: integer and float registers advance apart; `.SysV_Eightbyte` splits an aggregate in eightbytes, and another rule passes the address of a copy as a pointer argument.
- **One form of aggregate result in registers**: the SysV eightbytes, or one integer register for a Win64 power of two. The callee writes the result to a buffer in its frame and loads the registers at the epilogue; the caller stores the registers into its destination after the call.
  - The caller needs one free general-purpose register for the destination address. It stores each integer part before reusing its register. It can store 4 or 8 bytes directly from an XMM register.
  - If both available general-purpose registers hold results, exchange the first result with the saved destination address. Store the second result, then use its register to reload the first. Restore the address slot without moving the stack pointer.
- **The allocator knows no convention by name** (`backend.Register_Convention`). It takes the registers that the procedure preserves, and for each call the registers that the call destroys: each register that the callee does not preserve, and each register that the call writes (rax, rcx, the argument and result registers, the target of an indirect call, rsi and rdi when there is no slot pairing). A value lives across a call only in a register outside that set.
- **The prologue saves each preserved register that the code writes**: the allocation, the scratch of the selection (rax, rcx, rdx, xmm0, xmm1), rsi and rdi when a string instruction runs, and what each call destroys. A register that holds the result at the epilogue is not restored. So `Preserve_All` and `.Interrupt_Return` save what they use, and a SysV procedure that calls a convention with arguments in r12 saves r12.
- **A cycle of register moves at a call breaks through a register that the call destroys**, or by an exchange (`xchg`, or three `xorps`) when none is free. A temporary outside that set can hold a value that lives across the call.
- **The return kind selects the exit**: `ret`, `iretq`, `sysretq`, or nothing for `.Naked`, which also has no prologue. The jump of the last `Return` to the epilogue falls through.
- **A procedure of `.Shared` pairing keeps its argument registers in the shadow space that its caller reserves** (decided by the owner on 2026-12-10), as the Microsoft x64 ABI intends: the caller reserves `shadow_space` bytes above the return address for the callee, and as the slots are shared, slot `k` has one home at `[rbp + 16 + 8k]`, for its integer or its float register. The prologue stores only the registers of the slots that hold parameters. The homes stay in the frame of the procedure, 8 bytes for each integer and each float register, only when `shadow_space` is less than 8 bytes for each integer register (a custom `#abi(...)`). A procedure of `.Independent` pairing keeps its rule: its parameters stay in their registers, or in homes of its frame when two of them share a place. Before, each Win64 frame held 64 bytes of homes that no slot shared ([../infrastructure/ir_stack_slots.md](../infrastructure/ir_stack_slots.md)).
  - **Each caller reserves the space.** A call of the selection reserves at least `shadow_space` bytes before it (`ssa_emit_call`, the `.Shared` path; the fast path of registers needs `shadow_space == 0`), and so do the stubs of a failed bounds check and of a trap (96 bytes, the place of the source above the first 48). The entry stubs reserve 32 bytes (`src/codegen/pe.fm`, `library/binary/pe/pe.fm`, the start of a COFF object in `library/binary/pe/object.fm`). A stub of a foreign procedure is a `jmp` that keeps the space of its caller. Windows and the UEFI firmware follow the ABI when they call the trampoline of a thread, a vectored handler, a window procedure or `efi_main`.
  - **A fiber starts with the space.** A new fiber enters `fiber_entry_trampoline` by a `ret`, not by a call, so its first frame puts the return address 32 bytes under the top of its stack on Windows (`FIBER_ENTRY_SHADOW_BYTES`).
  - **An `#asm` body that calls a procedure of `.Shared` pairing reserves `shadow_space` bytes above the return address**, as any caller of the ABI does. No `#asm` of the library calls a procedure.
- **A C variadic call** passes each argument after the fixed ones with the promotions of C, which the lowering applies (`f32` to `f64`, a narrower integer to 64 bits with its sign, a string to its data pointer). The selector classes it by its IR type, sets `al` to the count of vector registers (`.SysV_Al_Xmm_Count`), or copies a float into the integer register of its slot (`.Win64_Shadow_Mirror`).

Refused: one set of caller-saved registers for each procedure, from its own convention. A Win64 procedure then kept floats in xmm6 to xmm15 across a call to a SysV procedure, which writes them (`tests/call_clobbers_follow_the_callee.fm`), and a caller kept values in r12 across a call that passes an argument there.

## Subtle points and day-one invariants

1. **SysV AMD64 mixed aggregates**: passing `{ f32, f32, i64 }` places bytes `0..8` in `xmm0` and bytes `8..16` in `rdi`. Flat slot tables cannot express this; `aggregate_rule = .SysV_Eightbyte` keeps eightbyte classification explicit.
2. **Hidden indirect return interaction with slot pairing**: on Win64 (`slot_pairing = .Shared`), an indirect return consumes slot 0 (`rcx`) and shifts all subsequent integer and floating arguments by one slot. On SysV (`slot_pairing = .Independent`), an indirect return consumes `rdi` without shifting XMM slots.
3. **Variadic arguments**: SysV requires `al` to hold the count of XMM argument registers used; Win64 mirrors floating variadic arguments into their paired integer registers.
4. **Non-standard exits and frames**: interrupts (`iretq`, optional CPU error code on stack), syscalls (`sysretq`), and naked stubs (`return_kind = .Naked`) differ from normal `ret` frames and must be explicit in `Abi_Descriptor`.
5. **Architecture scoping**: a descriptor belongs to the architecture of its `architecture` field. The checker refuses a procedure body or a call that uses a descriptor for another architecture. For a call, use the concrete callee signature after resolution, including an indirect operand or a generic instance. Report the mismatch at the call. A procedure type or a foreign declaration can name another architecture when no code calls it. Cache the call verdict on the signature so a call needs no descriptor comparison. WebAssembly has no native register convention, so its existing checks still apply.
   Semantic replay accepts a call only if the current callee signature still fits the target. On a mismatch, use ordinary checking to report the error at the call.
   A type inquiry or `#procedure_of_call` can inspect a foreign signature without calling it. Keep argument and overload checks.
   The inspection leaves the signature's ABI flags intact. Check them again when a call can run, including a required `#run` input.
   `compiles(call)` tests the call itself. A cached specialization or replay must give the same answer as the first check.
   A register-free naked descriptor can be declared on any architecture. On Darwin arm64 it cannot describe an emitted procedure body or an ordinary call. Check a concrete body even when the program only takes its address. This includes generic and baked instances. A foreign declaration or a procedure type by itself does not need an executable layout.
   Darwin arm64 uses the canonical AAPCS64 layout. Compare its standard descriptors by identity. For a custom descriptor, accept prefixes of the canonical register banks only if the classified signature fits those prefixes. Check the stack, return instruction and context contract before selection. An indirect result needs the canonical result address and no mirror. An unused indirect result rule does not constrain a direct result. A C variadic call needs the Darwin stack rule. A narrower preservation claim is conservative; emitted bodies keep the native preserved registers.
6. **A read-only aggregate parameter passes on** (decided on 2026-12-11, for the place of an allocation). A procedure reads an aggregate parameter that it neither writes nor takes the address of in the memory of its caller (`FLAG_PARAM_IN_MEMORY`), and copies one that it writes or whose address it takes. So nothing writes that memory while the procedure runs, and the lowering passes it as it is, with no copy, to a callee of the convention of Formula or `contextless`, which follows the same rule (`lower_read_only_parameter`). A callee of a C convention gets a copy: C may write its own. Reason: `allocate_bytes_non_zeroed` passes its `Source_Place` of 40 bytes to the call through the allocator, and the copy, 16 IR instructions, took it past the 64 that the inliner takes from a callee that calls; the copy of an `Allocator` went too. A release build of `src/driver` runs 0.41% fewer instructions (`tests/aggregate_parameter_forward.fm`).
   - **A parameter that came in registers goes on from its home** (decided on 2026-12-11). The SysV prologue stores each eightbyte of such a parameter at a fixed place of the frame, and nothing writes it after. So the register path of a call reads an argument that passes the parameter on from that home, as it reads an argument in a slot (`ssa_parameter_home`). Before, only a slot took that path, and a string that passed on took the general path, which stages every argument of the call on the stack and loads it back: `check src/driver` ran 0.29% more instructions than before the parameters passed on, most of it in `body_lookup_local_binding`, which passes its name on. Now it runs 0.19% fewer (`tests/aggregate_parameter_forward_registers.fm`, for Linux: a call of Windows x64 stages its arguments in the shadow space).

## Refused forms

- **Separate hardcoded code paths per convention**: multiplying `if is_win64 ... else if is_sysv ...` branches across checker, IR, and codegen causes silent drift whenever a new convention or target arrives.
- **Stringly-typed ABI names in the backend**: string comparisons belong only at parse time when mapping `"win64"` / `"c"` / `"contextless"` onto predefined `Calling_Convention` values.
- **Custom ABI DSL**: declarative Formula structs plus `#run` cover every real ABI without inventing a second specification language.
