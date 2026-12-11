# The context

## Purpose

The context is a record that each procedure of the default call form can read without a parameter: `context.allocator`, `context.temp_allocator`, `context.logger`, and the fields that a program adds. It is the form of Jai: a program changes a field for a block of code, and each call inside the block sees the change, with no parameter through each layer.

## Constraints

- **Zero cost where it is not used.** The code of the system of modus reads no implicit context today (a rule of modus). After the translation, that code must not pay one instruction or one register for the context.
- **The context of modus is not the context of formula.** The context of a modus process is a plain record at `CONTEXT_ADDRESS`: 20 handles and 24 values (`docs/MODULE_CONTRACT.md` of modus, "6. The context"). Property 19 of modus says that a language can copy its fields into a language feature, and that the system does not know about it. formula follows that rule: the system record stays a record of the system.
- **A thread has its own context.** No context is global.

## What the context holds

The base library declares the record `Context` with these fields:

| Field | Type | Use |
|---|---|---|
| `allocator` | `Allocator` | The allocator of `new` and `make` when the call names none |
| `temp_allocator` | `Allocator` | The scratch allocator: its owner resets it with `free_all(context.temp_allocator)` |
| `logger` | `Logger` | A procedure and its data. The base library writes nothing on its own |
| `assertion_failed` | `proc "contextless" (message: string, place: Source_Place)` | Called by `assert` and `panic`, with the message and the place of the call, and by each failed check of the language: a bound, a division, `u.(T)`, `m.?` and `unreachable()`. Where no context is in force, the check calls the one of the default context (section "A check with no context"). nil, the default, traps. After the handler, the code traps: it does not go on |
| `thread_index` | `u32` | The index that the creator of the thread gave |
| `user_ptr` | `rawptr` | Caller-owned pointer passed through the implicit context |
| `user_index` | `int` | Caller-owned integer passed through the implicit context |

**The defaults of the allocators come from the library of the system.** `std:os` gives `context.allocator` the heap of the system (`os.heap_allocator`) and `context.temp_allocator` an arena of the thread, with `#context_default name = value`. A program that does not import `std:os` (the kernel of modus, an EFI application) has no default allocator, and sets its own with `#context_default` or `push_context`.

- **An allocation with no allocator is a fault of the program.** A debug build stops at it with the reason (`target.DEBUG`); a release build returns `.Invalid_Argument`.
- **`#context_default name = value`** gives the default of a field that exists, base or added, once in the program; a second one is an error. Reason: the base library knows no system, and the library of the system must not need a field of its own for its allocator.
- **A tracking allocator is a choice of the program.** `std:memory` gives one that wraps another allocator; a program installs it with `push_context` where it wants the report. No build mode wraps an allocator on its own.

**A program adds fields** with `#add_context name: T = default`, at file scope. The compiler builds `Context` from the base fields and the added fields, in the order of their source modules and of their place in the source. Example: the binding of modus adds the system record.

```
// In the binding of modus (modus:system), not in the system contract.
#add_context system: ^operation.Context

entry :: proc "c" (record: ^operation.Context) -> ! {
	c := context_default()
	c.system = record
	push_context c {
		run() // run and each callee read context.system
	}
	exit(0)
}
```

The size of `Context` is a measure: the base fields take 80 bytes. A copy at each `push_context` costs its size. A large context is a choice of the program, not a fault, so it gives no warning (decided on 2026-12-10; [diagnostics.md](diagnostics.md), "Warnings").

## How the context travels

- **In a register: `r15`.** A procedure that uses the context receives its address in `r15` and keeps it there. `r15` is callee-saved in System V, so a call through a `"c"` procedure of another language keeps it.
- **Only where it is used.** After the typecheck, the compiler computes `uses_context` for each procedure: it reads `context`, or it calls (directly, or through a procedure value of the default form) a procedure that uses it. The fixed point is computed over the call graph in one pass of the strongly connected components. A procedure with `uses_context = false` gets `r15` as an ordinary callee-saved register. So the translated code of modus, which reads no context, pays nothing: no register is reserved and no instruction is added.
- **A procedure value.** A value of type `proc()` can hold a procedure that uses the context, so an indirect call through it keeps `r15` live. A value of type `proc "contextless" ()` cannot. The translated code of modus uses the contextless form for each procedure value that the system calls.
- **`push_context c { ... }`** copies `c` to the stack of the current procedure, sets `r15` to the copy for the block, and restores `r15` at each exit of the block, as a `defer` does. The short form `push_context(temp_allocator = scratch) { ... }` copies the current context and changes the named fields.
- **A field of `context` is read-only.** `context.temp_allocator = x` is refused: a change is a `push_context` or an assignment of a whole context. Reason: one mechanism, with a clear scope, and no question of whether a callee changed the context of its caller.
- **`context = value` is a `push_context` of the rest of its block** (section "An assignment to the context"). It is the form of Odin, and the form of the translated code of modus.
- **A `"c"` procedure has no context at its entry.** If it reads `context` before a `push_context` or a `context = value`, the compiler refuses it with the place of the read. `context_default()` gives the base fields with the defaults of the program.
- **A procedure with no context calls a procedure of the default form only with a context.** In a `"c"`, `"contextless"` or `"win64"` procedure, outside a `push_context` and before a `context = value`, a call of a procedure of the default form, or through a value of such a procedure type, is an error at the call: "`plain` needs the context", with ``help: call it inside `push_context`, or after `context = value` `` (`Body_Checker.context_absent`, `callee_needs_context`, `tests/error_call_needs_context.fm`). It holds when the callee reads no field: each check of the callee (a bound, a division, `u.(T)`) reports through the handler of the context in r15, and before this rule the callee read whatever r15 held. An `#asm` procedure is its instructions as written, so a call of one needs no context. The fix of such a call is the form of the callee when it needs no context (`os.heap_allocator`, `lexer.token_text`), else a context in the caller. Measured on 2026-12-09: 15 calls in this repository (2 in `library/`, 9 in `src/driver`, 4 in `tests/`), each fixed at its root; 0 in the sources of modus once `#asm` procedures are left out (124 calls of 30 `#asm` procedures such as `processor_self`).
- **A new thread** starts with the context that its creator gives in the start record.

## An assignment to the context

`context = value` takes a whole `Context` (`{}`, `context_default()`, a variable). From the assignment to the end of its block, the code runs with that context; at the end of the block, and at each exit from it (`return`, `break`, `continue`), the context before the assignment comes back. This is the rule of Odin: an assignment to the context is restored at the end of its scope. The 19 uses in `src` of modus (8 files) are in `"contextless"` procedures that give a zero context (`context = {}`) to the code of the cryptography of Odin that they call.

- **The parser nests it.** When a list of statements ends (a block, the statements of a `case`, an inserted text of statements), each `context = value` becomes `push_context value { the statements after it }`. The check, `uses_context`, the lowering, the restore at each exit and the interpreter are then those of `push_context`, with no second path. A later assignment in the same block nests in the earlier one, so each restore gives back the context of its own point.
- **`uses_context` sees a push.** The value is checked outside the push, so `context = context_default()` reads no context, and `c := context; c.f = x; context = c` reads it at `c := context`. After the assignment, a read or a call is inside the push and marks nothing.
- **The value is whole.** `context = {allocator = a}` is a `Context` with the other fields zero, as in Odin; it is never the short form of `push_context(allocator = a)`, which keeps the other fields. The short form is told apart by its token, `push_context`.
- **A block that ends with a `return` after the assignment ends with a `return`**: the check of the missing return looks into the body of a `push_context`.
- **A `"c"` or `"contextless"` procedure** gets a context for the code after the assignment: a call of a procedure of the default form is allowed there, and a failed check there calls the handler of that context, as in a `push_context` of such a procedure.

## A check with no context

Decided by the owner on 2026-12-11. A failed check of the language where no context is in force calls the handler of the default context of the program, in debug and in release: a bound, a slice, a division, `u.(T)`, `m.?`, `unreachable()`, `assert` and `panic`, and the checks that only debug keeps. No context is in force in a procedure of another convention than Formula (`"contextless"`, `"c"`, `"win64"`) outside its `push_context` blocks and before a `context = value`; inside them, the check calls the handler of the context of the block, as a procedure of the Formula convention does.

- **The handler is the one of the defaults**: the value of `#context_default assertion_failed`, which the start of the program writes into the record of the defaults with the other defaults. With none, the default is nil, and the check traps with no report, as a check whose context holds nil does. The runtime gives no handler of its own.
- **What the handler gets**: the message and the place of the check, as with a context. It is a `"contextless"` procedure, so it reads no context; it pushes one (`push_context()`, a copy of the defaults) when it calls code that needs one, as now.
- **How the check builds the context of the report**: the failure of the check, a cold block that never returns, sets `r15` to the record of the defaults (`Context_Default_Address`), then calls `bounds_failed` or `trap_failed` of the prelude, which read the handler from `r15` as for any check; `assert` and `panic` read it from the record. No copy: the prelude only reads the record, and the handler gets no context. The check allocates nothing, and the procedure keeps `r15` for its values outside the failure, so a procedure with no context still pays no register for it.
- **The lowering decides it, once, at the place of the check** (`FLAG_CHECK_DEFAULT_CONTEXT`), and an inlined check keeps the decision of its source, so debug and release give the same report and the same exit code ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "The trap messages come from the IR").
- **A program that sets a default handler uses the context**: the record of the defaults exists and the start of the program fills it, even when no procedure reads `context`.
- **Odin does a weaker form.** A runtime check of Odin with no context (`bounds_check_error_contextless`, `type_assertion_check_contextless`) prints the place and a fixed message on the standard error, then traps (`print_caller_location`, `bounds_trap`); only a check with a context calls `context.assertion_failure_proc`. So a program of Odin cannot make the failure of a contextless check its own report: a runner of tests cannot count it, a compiler cannot give its internal error.
- Refused: **a handler of `SIGILL`** (and of the exceptions of Windows) that turns a bare trap into a report. The signal loses which check failed and its message; it needs code for each system; and a handler of a signal can only call what is safe in a signal, a poor place to write a report.
- Refused: **the default context copied on the stack** for each failure. The prelude only reads it, and the copy costs the size of the record in each cold block.
- **Measured on 2026-12-11** on `src/driver` (826e2bb2), which sets a default handler. The reports of the checks with no context first added 5,159 failures in release (18,597 calls of `bounds_failed` and `trap_failed` against 13,438), about 107 bytes each: +552,960 bytes of code (+7.4 %), and +221,184 in debug (+3.6 %). Most are the checks of the procedures with no context of the library, which the inliner copies into each caller: the check of `std:io.write_all` had 448 failures in 61 procedures. The place in the read-only data and the failures shared in a procedure ("The state of the compiler") then brought a failure to about 20 bytes and release to 12,246 failures. Release code is 6,467,584 bytes, 978,944 fewer than at 826e2bb2 (-13.1 %), and debug code 5,353,472, 712,704 fewer (-11.7 %). The read-only data grows by 237,568 bytes in release and 299,008 in debug, the 24 bytes of each place (9,656 places in release, 12,083 in debug), so the release file is 741,320 bytes smaller (-9.2 %). With `--threads 1` a build takes 0.28 % fewer instructions in debug and 0.12 % fewer in release; `formula check` takes 0.006 % more, for the larger prelude that it checks. A program that sets no default handler keeps the code of its checks with no context, which still trap at once.
- Before 2026-12-11 a check with no context trapped with no report. In debug that held for each such check; in release a check that the inliner moved into a procedure with a context reported, until the selector read the procedure of the source of the check, and the contextless procedures of the library that the compiler calls (`std:strings.has_prefix`, `trim_prefix`) stopped the compiler on `SIGILL` with no internal error.

## The cost

| Case | Cost |
|---|---|
| A procedure that uses no context | None |
| A procedure that uses it | One register of 15 is not allocatable in its body; `context.f` is one load from `[r15 + offset]` |
| `push_context` | A copy of the record on the stack, two moves of `r15` |
| A call between procedures that both use it | None: `r15` stays |

## Refused forms

- **The context as a hidden first parameter** (the form of Odin). Each call then passes it in `rdi` and shifts the other parameters. A procedure that uses no context but calls one that does keeps it live anyway. The register form costs nothing on the calls.
- **The context in thread-local storage** (`fs` or `gs`). modus uses `gs` for the record of the thread and its kernel ring. A load through a segment is as cheap as `r15`, but the context then belongs to the thread and not to the call: each `push_context` writes memory of the thread, and an early return that skips its restore leaves the change to the caller.
- **The modus record as the context of formula.** Property 19 of modus forbids it: a contract of the system does not depend on a feature of one language.
- **A writable context field** (`context.x = y` in Jai and Odin). Each write is a copy of the whole record or a change that a callee leaks to its caller. `push_context(x = y)` names the field and its block. modus writes no field.
- **`context = value` that lasts to the end of the procedure.** A reader then cannot see where the change ends. The end of the enclosing block is the scope of Odin, and the code of modus depends on it.
- **Fields added by the build program during the compile.** The layout of `Context` is fixed before the first procedure is generated ([metaprogramming.md](metaprogramming.md), "The phases and the waves"). An added field after that point changes code that exists.

## The state of the compiler

- **The base fields have the types of the compiler until the base library exists.** `Allocator` and `Logger` are records of two `rawptr` (`procedure`, `data`), and `assertion_failed` is a `proc "contextless" (message: string)`. The base library will give them their types, and the compiler will then read `Context` from it.
- **`uses_context` is a closure over the calls, not over the strongly connected components.** Each call outside a `push_context` is an edge from the caller to the callee. A work list over the edges, sorted by callee, marks each caller once, so the cost is linear in the count of calls.
- **A `push_context` restores `r15` as a defer does.** The lowering keeps the old `r15` as an SSA value, and each exit of the block (its end, `break`, `continue`, `return`) sets `r15` to that value again. A procedure with a `push_context` keeps `r15` out of the allocation even when it reads no context at its entry. It changes `r15` and gives it back, as a callee-saved register needs.
- **assert and panic read the context** where a context is in force: they call `assertion_failed` when it is not nil, then trap. Where none is, they read the default context (section "A check with no context"). A failed bounds check does the same through `bounds_failed` of the prelude, written in formula: it builds `index 8 is out of the bounds 0..<8` (or `slice bound 9 is out of the bounds 0..=4`) on its stack and calls the handler with the place of the index. The other checks of the language (a division, `u.(T)`, `m.?`, `unreachable()`) do the same through `trap_failed` of the prelude, with a fixed message ("division by zero", "the union does not hold int") that the IR keeps with the place on the `Trap` ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "Decisions"). An index that the code checks marks the reading of the context, as an assert does. An index under `#no_bounds_check` (on its statement or its procedure) has no check, so it marks nothing: a procedure whose indexes all go unchecked keeps `r15` for its values. Before, the check marked each index, and the loops of `#no_bounds_check` lost a register.
- **A bounds check stays one instruction.** The backend jumps (`jae`) to a failure placed after the body of the procedure. The failure moves the index and the limit from the registers of the check to the arguments of `bounds_failed`, then calls it with the address of the place. A form with a branch and a call block in the IR was refused: it doubled the blocks of a procedure that indexes, and the liveness of the backend costs values × blocks. The interpreter calls `bounds_failed` from the same instruction, so `#run` gives the same message.
- **The place of a failed check is constant data.** Each place is one `Check_Place` of the prelude, 24 bytes in the read-only data, and the failure loads its address with one `lea` (`rodata_add_check_place`). Each check of the place, and each copy of it that the inliner makes, points at the same record. `trap_failed` gets its place in the same way. Before 2026-12-11 each failure wrote a `Source_Place` on its stack with twelve instructions, about 60 of the 107 bytes of a failure.
- **The record holds no address.** It names the path of the file and the name of the procedure, the strings that the read-only data holds once, by their distance from the record, with their lengths, the line and the column (six `i32`). Each output copies the read-only data as one block, so a distance holds wherever the program is loaded. `bounds_failed` and `trap_failed` turn the record into the `Source_Place` of the handler (`check_place_source`), only when a check fails.
- Refused: **a `Source_Place` in the read-only data.** Its two strings are addresses, so each place gave two rebases, and the constant data of a module that holds a rebase stays writable until the load ([../infrastructure/outputs.md](../infrastructure/outputs.md)); `tests/dce_stack_rodata.fm` keeps the read-only data of a bounds check free of rebases. It also took 40 bytes for each place against 24.
- **The checks of one place share one failure in a procedure.** The inliner copies a check into a procedure once for each call of its callee. The first copy writes the failure. A copy with the same registers jumps to it; a copy with other registers moves its index and its limit, then jumps into the failure after its moves (`flush_bounds_stubs`). The check stays `cmp; jae`.
- Refused: **one failure for each place, shared between procedures.** A copy in another procedure still needs its moves and a `jmp rel32`, about 11 bytes, against about 20 for a failure of its own. On `src/driver` (826e2bb2) the gain is at most about 47,000 bytes of the 6.5 MB of release code (0.7 %), before the 780 shared failures that it adds. Those failures would be code outside each procedure: the unwinding tables of Windows, the frames of `--debug-info` and the sizes of the symbols would need a new kind of code, and the merge of the workers a new kind of patch.
- **`assert` and `panic` keep their stores.** They call the handler in the IR, with the place as a value on the stack, as each call that takes a `Source_Place` does. `src/` holds 17 of them.
- **The runner gives each call a copy of the default context**, as the entry of a thread will.

## Subtle points

- **Inlining keeps the analysis right.** `uses_context` is computed before inlining. An inlined procedure that reads the context makes its caller use it, and the caller was already marked by the call.
- **The interpreter of compile-time code** gives `#run` code a context too. Its allocator is the arena of the compile-time memory, and its logger writes to the messages of the compiler ([metaprogramming.md](metaprogramming.md)).
