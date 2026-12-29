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
| `assertion_failed` | `proc "contextless" (message: string, place: Source_Place)` | Called by `assert` and `panic`, with the message and the place of the call, and by each failed check of the language: a bound, a division, `u.(T)`, `m.?` and `unreachable()`. Where no context is in force, the check calls the one of the default context (section "A check with no context"). On Linux and Windows the default writes the failure to the standard error (section "The handler of the system"); on another target it is nil, which calls nothing. After the handler, the code traps: it does not go on |
| `thread_index` | `u32` | The index that the creator of the thread gave |
| `user_ptr` | `rawptr` | Caller-owned pointer passed through the implicit context |
| `user_index` | `int` | Caller-owned integer passed through the implicit context |

**Hosted allocators depend on the target, not on imports.** Linux and Windows load `std:sys/allocators` with `std:sys/failure`. The heap and the thread's temporary arena share their implementations with `std:os`. Removing an unused import cannot remove a default. Startup installs the procedures, not the storage. The first temporary allocation creates the arena. Modus, EFI and freestanding programs supply their own defaults or use `push_context`.

The loader finishes the program's imports before it adds the hosted modules. This keeps runtime-only dependencies out of workspace results. A module that the program also imports stays visible.

The lexer records possible reads of the context alongside the existing token facts. Without a read, the loader can omit the allocator module and its platform bindings. An insert or an open workspace can supply more code, so both keep the module available. Reachability still decides what enters the binary.

A reachable allocator field, a copy of `context` or a call to `context_default()` keeps the allocator defaults. A copy can expose both fields. Reporting a check alone does not require the heap. On Windows, cursor and COM pointers use individual global initializers. A module-wide initializer kept unrelated data in every program that loaded the Windows memory bindings.

- **An allocation with no allocator is a fault of the program.** A debug build stops at it with the reason (`target.DEBUG`); a release build returns `.Invalid_Argument`.
- **`#context_default name = value`** sets one field. A program default replaces only the system default for that field, regardless of module order. Two program defaults for the same field are an error.
- **A tracking allocator is a choice of the program.** `std:memory` gives one that wraps another allocator; a program installs it with `push_context` where it wants the report. No build mode wraps an allocator on its own.

**A program adds fields** with `#add_context name: T = default`, at file scope. The compiler builds `Context` from the base fields and the added fields, in the order of their source modules and of their place in the source. Example: the binding of modus adds the system record.

The context builder owns the layout from type creation until publication. Keep the layout active throughout preparation.
Otherwise the generic record walk sees no declaration and publishes an empty record.
A condition that needs a size or member must retry after publication, including through an alias, constant or enclosing record.
A pointer needs only its own size. Independent conditions can still contribute fields.
An empty literal needs only the record identity. A nonempty literal needs the field list before it can check its initializers.
If a field's layout needs the context layout or one of its members, the dependency is circular (E6185).
Only a completed layout closes registration. A condition resumed after that point can select ordinary declarations.

A context default uses the same conversion to `any` as a global initializer.
A variable supplies its address. A computed value needs storage that outlives startup.
An explicit `nil` leaves both the address and type ID zero.

A constant or a file assertion can execute `#run` before the pass that checks all defaults.
If that run reads the context, check the initializer and record its conversion before lowering it.
This also applies to an operand whose type is already known. The type alone does not say where to store the value.
Defer the conversion while dependencies are pending. A later check of the same expression must reuse the recorded conversion.

An expression probe cannot decide whether a member exists while the builder owns the layout.
Carry a request for the active `Context` through nested probes to the enclosing check.
Count the blocked read with other layout cycles during that evaluation.
This lets a dimension distinguish an unavailable value from an invalid bound, even through a constant.
An independent operand starts with the new count and can still disprove the probe.
Restore the count when leaving the probe. Pass a pending layout request to its parent once.
During declaration preparation, leave the condition for the existing declaration wave.
During field construction, the same request makes the field depend on its own layout (E6185).
After publication, a missing member gives false and a newly selected field or default gets E5112.
This dependency gives probes no permission to run code or wait for future names.
If the same operand also reports an unknown name, it already fails in the current scope.
Report a missing name to the probe even when constant folding has no value for another part of the same dimension.
Keep that decision local to the probe. An inner probe can return false to a valid outer expression.

Freeze field offsets and the list of defaults together when declaration preparation publishes `Context`.
A `#run` can read both while deciding which declarations exist. Rebuilding the record afterwards can invalidate an earlier read.
A branch selected during preparation contributes its declarations. Ignore inactive branches.
Reject a field or default first registered after publication with E5112, even if nobody reads it.
A default expression already in the list can still wait for a constant.
If a field type has no layout, stop before checking code that reads the incomplete record.

Collect only the active declarations, including separate defaults. Resolving their types can create other fields.
Reserve the context fields together after that step. Keep the defaults in program storage sized from the declarations.
A field name identifies one slot. Reject a second field of the same name, including a base field.
A program can replace a system default with `#context_default` without creating a second slot.
Check the size with wide arithmetic before storing offsets. Reject a layout that cannot fit the size of a type.
Never publish a wrapped size or a prefix of the defaults.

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
- **Only where it is used.** A procedure that reads the incoming context sets `uses_context`.
  A call through a value with an implicit context sets `calls_indirect_ctx`. A global variable names storage, so its call is indirect too.
  Only a known procedure gives a direct call edge. The checker propagates both flags through those edges until neither changes.
  A call inside a local context gets its context there. Image selection reads the result of the check.
- **A procedure value.** A value of type `proc()` can hold a procedure that uses the context, so an indirect call through it keeps `r15` live. A value of type `proc "contextless" ()` cannot. The translated code of modus uses the contextless form for each procedure value that the system calls.
- **Procedure values keep their calling convention.** Matching register layouts do not establish that the target checks the caller's context. A named or literal contextless procedure can become a Formula closure through a static adapter that checks effects before forwarding. A contextless closure or a procedure value whose target is unknown has no such proof. A thin procedure conversion can also change the address of the target if it inserts an adapter. Keep the contextless type or write a Formula adapter for those conversions. The convention also distinguishes `"contextless"` from `"c"`, `"sysv"`, and `"win64"`.
- **`push_context c { ... }`** copies `c` to the stack of the current procedure, sets `r15` to the copy for the block, and restores `r15` at each exit of the block, as a `defer` does. The short form `push_context(temp_allocator = scratch) { ... }` copies the current context and changes the named fields.
- **A field of `context` is read-only.** `context.temp_allocator = x` is refused: a change is a `push_context` or an assignment of a whole context. Reason: one mechanism, with a clear scope, and no question of whether a callee changed the context of its caller.
  The rule follows projections into the record, including inserted targets and targets in an assignment list. It does not prevent writes to separate storage reached through a pointer or slice stored in the context.
- **`context = value` is a `push_context` of the rest of its block** (section "An assignment to the context"). It is the form of Odin, and the form of the translated code of modus.
- **A `"c"` procedure has no context at its entry.** If it reads `context` before a `push_context` or a `context = value`, the compiler refuses it with the place of the read. `context_default()` gives the base fields with the defaults of the program.
- **A procedure with no context calls a procedure of the default form only with a context.** In a `"c"`, `"contextless"` or `"win64"` procedure, outside a `push_context` and before a `context = value`, a call of a procedure of the default form, or through a value of such a procedure type, is an error at the call: "`plain` needs the context", with ``help: call it inside `push_context`, or after `context = value` `` (`Body_Checker.context_absent`, `callee_needs_context`, `tests/error_call_needs_context.fm`). It holds when the callee reads no field: each check of the callee (a bound, a division, `u.(T)`) reports through the handler of the context in r15, and before this rule the callee read whatever r15 held. An `#asm` procedure is its instructions as written, so a call of one needs no context. The fix of such a call is the form of the callee when it needs no context (`os.heap_allocator`, `lexer.token_text`), else a context in the caller. Measured on 2026-12-09: 15 calls in this repository (2 in `library/`, 9 in `src/driver`, 4 in `tests/`), each fixed at its root; 0 in the sources of modus once `#asm` procedures are left out (124 calls of 30 `#asm` procedures such as `processor_self`).
- **A new thread** starts with the context that its creator gives in the start record.

## An assignment to the context

`context = value` takes a whole `Context` (`{}`, `context_default()`, a variable). From the assignment to the end of its block, the code runs with that context; at the end of the block, and at each exit from it (`return`, `break`, `continue`), the context before the assignment comes back. This is the rule of Odin: an assignment to the context is restored at the end of its scope. The 19 uses in `src` of modus (8 files) are in `"contextless"` procedures that give a zero context (`context = {}`) to the code of the cryptography of Odin that they call.

- **The checked target decides whether to push.** The checker follows expression insertions, including nested insertions, to the final target. A whole `context` target does not read the incoming context. The checker and lowering use the checked insertion without running its generator again.
- **A push requires one target, one value and plain `=`.** Target lists, tuple unpacking, compound assignments, `#secure` and `next` cannot push a context. Writes to separate storage reached through context fields keep their ordinary assignment rules.
- **Each push records a restore at the depth of its block.** A later assignment in the same block records another restore. The restores run in reverse order.
- **`uses_context` sees a push.** The value is checked outside the push, so `context = context_default()` reads no context, and `c := context; c.f = x; context = c` reads it at `c := context`. After the assignment, a read or a call is inside the push and marks nothing.
- **The value is whole.** `context = {allocator = a}` is a `Context` with the other fields zero, as in Odin; it is never the short form of `push_context(allocator = a)`, which keeps the other fields. The short form is told apart by its token, `push_context`.
- **A block that ends with a `return` after the assignment ends with a `return`**: the check of the missing return looks into the body of a `push_context`.
- **A `"c"` or `"contextless"` procedure** gets a context for the code after the assignment: a call of a procedure of the default form is allowed there, and a failed check there calls the handler of that context, as in a `push_context` of such a procedure.

## A check with no context

Decided by the owner on 2026-12-11. A failed check of the language where no context is in force calls the handler of the default context of the program, in debug and in release: a bound, a slice, a division, `u.(T)`, `m.?`, `unreachable()`, `assert` and `panic`, and the checks that only debug keeps. No context is in force in a procedure of another convention than Formula (`"contextless"`, `"c"`, `"win64"`) outside its `push_context` blocks and before a `context = value`; inside them, the check calls the handler of the context of the block, as a procedure of the Formula convention does.

- **The handler is the one of the defaults**: the value of `#context_default assertion_failed`, which the start of the program writes into the record of the defaults with the other defaults. With none, it is the handler of the system on Linux and Windows (section "The handler of the system"); on another target it is nil, and the check traps with no report, as a check whose context holds nil does.
- **What the handler gets**: the message and the place of the check, as with a context. It is a `"contextless"` procedure, so it reads no context; it pushes one (`push_context()`, a copy of the defaults) when it calls code that needs one, as now.
- **How the check builds the context of the report**: the failure of the check, a cold block that never returns, sets `r15` to the record of the defaults (`Context_Default_Address`), then calls `bounds_failed` or `trap_failed` of the prelude, which read the handler from `r15` as for any check; `assert` and `panic` read it from the record. No copy: the prelude only reads the record, and the handler gets no context. The check allocates nothing, and the procedure keeps `r15` for its values outside the failure, so a procedure with no context still pays no register for it.
- **The lowering decides it, once, at the place of the check** (`FLAG_CHECK_DEFAULT_CONTEXT`), and an inlined check keeps the decision of its source, so debug and release give the same report and the same exit code ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "The trap messages come from the IR").
- **A program that sets a default handler uses the context**: the record of the defaults exists and the start of the program fills it, even when no procedure reads `context`.
- **Odin does a weaker form.** A runtime check of Odin with no context (`bounds_check_error_contextless`, `type_assertion_check_contextless`) prints the place and a fixed message on the standard error, then traps (`print_caller_location`, `bounds_trap`); only a check with a context calls `context.assertion_failure_proc`. So a program of Odin cannot make the failure of a contextless check its own report: a runner of tests cannot count it, a compiler cannot give its internal error.
- Refused: **a handler of `SIGILL`** (and of the exceptions of Windows) that turns a bare trap into a report. The signal loses which check failed and its message; it needs code for each system; and a handler of a signal can only call what is safe in a signal, a poor place to write a report.
- Refused: **the default context copied on the stack** for each failure. The prelude only reads it, and the copy costs the size of the record in each cold block.
- **Measured on 2026-12-11** on `src/driver` (826e2bb2), which sets a default handler. The reports of the checks with no context first added 5,159 failures in release (18,597 calls of `bounds_failed` and `trap_failed` against 13,438), about 107 bytes each: +552,960 bytes of code (+7.4 %), and +221,184 in debug (+3.6 %). Most are the checks of the procedures with no context of the library, which the inliner copies into each caller: the check of `std:io.write_all` had 448 failures in 61 procedures. The place in the read-only data and the failures shared in a procedure ("The state of the compiler") then brought a failure to about 20 bytes and release to 12,246 failures. Release code is 6,467,584 bytes, 978,944 fewer than at 826e2bb2 (-13.1 %), and debug code 5,353,472, 712,704 fewer (-11.7 %). The read-only data grows by 237,568 bytes in release and 299,008 in debug, the 24 bytes of each place (9,656 places in release, 12,083 in debug), so the release file is 741,320 bytes smaller (-9.2 %). With `--threads 1` a build takes 0.28 % fewer instructions in debug and 0.12 % fewer in release; `formula check` takes 0.006 % more, for the larger prelude that it checks. A program that sets no default handler keeps the code of its checks with no context, which still trap at once.
- Before 2026-12-11 a check with no context trapped with no report. In debug that held for each such check; in release a check that the inliner moved into a procedure with a context reported, until the selector read the procedure of the source of the check, and the contextless procedures of the library that the compiler calls (`std:strings.has_prefix`, `trim_prefix`) stopped the compiler on `SIGILL` with no internal error.

## The handler of the system

Decided by the owner on 2026-12-11. Before, a program with no `#context_default assertion_failed` stopped on a failed check with the exit code 132 and wrote nothing, in debug and in release. The rule of the owner is that a message says what failed, where, and what to do next.

- **A program of Linux or Windows has a default handler.** The loader adds `std:sys/failure` to each program of these systems, as it adds `std:sys/windows/start` to each program of Windows. The module holds `report` and gives it with `#context_default assertion_failed = report`. `report` writes the failure to the standard error; then the code traps, as after any handler.
- **The text has the form of a diagnostic** ([diagnostics.md](diagnostics.md), "A failed check of a program"): the place as `file:line:column`, `error:`, the message of the check, then a note that names the procedure.

  ```
  failures.fm:34:16: error: index 5 is out of the bounds 0..<1
      note: the program stopped in the procedure `check`.
  ```

- **No `help:` line.** The reader of the text is often a user of the program, who cannot change it; its author needs the place and the message, which the head gives. A debugger stops at the trap, at the instruction of the check.
- **An `assert` with no message says its condition**: "the assertion `count == 0` failed", the text of the condition in the source. Before, it gave an empty message, and a handler had nothing to write. An empty message that a program gives itself (`panic("")`) is written "the message is empty".
- **The checker validates failure messages before lowering.** `panic`, `panic_contextless`, `assert` and the assertion aliases take an optional message of type `string`. With no message, `panic()` passes an empty string to the handler. `panic_contextless` traps without evaluating its message or calling the handler. `unreachable()` and `intrinsics.trap()` take no arguments. The check applies even when the target has no handler.
- **A program's own handler takes priority.** The checker records the source of each default. Only the system handler follows the reachability rule for failed checks.
- **It enters a program only where something can call it.** The walk of reachability marks `report` where it reaches a call of the handler: a procedure that reads the context or pushes one (the procedures of the prelude read it), an `assert`, a `panic` or `context_default()` (`dce_mark_handler`). It asks once for each procedure, not at each node: a test of each node cost 3 million instructions in a debug build of `src/driver` (+0.06 %). Then the start writes it into the record of the defaults. A program that has no check and reads no context, as `examples/hello`, carries none of its code: it keeps its 12,840 bytes. A program with one bounds check grows from 13,016 to 13,256 bytes, in debug and in release: `report` and its helpers take 1,402 bytes of code in release, in the room that the page of the code had left. The walk also stopped counting a division by a positive literal as a check (`dce_literal_divisor`), as the lowering writes no check for it: the `% 10` of `bounds_number` of the prelude brought `trap_failed` (236 bytes) into each such program once its checks reported. `src/driver` sets its own handler, so it keeps its size.
- **`report` is safe in any state of the program.** It is `"contextless"`, allocates nothing, and makes no check of its own (`#no_bounds_check`, no division), so a fault in it does not call it again. It builds the text on its stack, in a buffer of 1,024 bytes, and writes it with one call of the system when it fits: the texts of two threads that fail at once do not mix. Its procedures are public, so a program's own handler can call `report` to write the same text, then do more.
- **The call of the system is in the files of each platform.** `failure_linux.fm` calls `write` on descriptor 2 (`intrinsics.syscall`) and calls it again after a partial write or `EINTR`. `failure_windows.fm` calls `start.write_standard_error`, which calls `GetStdHandle` and `WriteFile` through the slots of the table of the start ([windows_availability.md](windows_availability.md)): the start module declares no foreign procedure, and `startup` keeps its table for this call. A failure before `startup` writes nothing. The module imports no `std:sys/linux` and no `std:sys/windows`: each program loads it, so it stays small, as the start module does.
- **A thread and a procedure with no context get the same text.** A check on any thread calls the handler of its context; a thread whose entry pushes a fresh context (`push_context()`) gets the defaults, so `report` too. A check where no context is in force calls the handler of the defaults (section "A check with no context"). The trap then ends the whole process.
- **The trap stays after the handler.** The end of a failed check is the same whatever handler runs, `report` or the program's own. A debugger stops at the instruction of the check, with its frames, and a core dump keeps them; an exit in the handler would end the process with no signal. A parent process tells a failed check from an exit of the program: on Linux the process ends on `SIGILL` (a shell gives 132); on Windows the exception `STATUS_ILLEGAL_INSTRUCTION` ends it with the code `0xC000001D`. A fixed exit code, as 2 of Go or 101 of Rust, can be a code that the program itself uses. On Windows the exception goes to the crash handling of the system, as a bare trap did before: Windows Error Reporting, or a debugger that the machine names. Under Wine 11 it starts `winedbg`, which writes `wine: Unhandled illegal instruction at address ... starting debugger...` after the text; a run with no display then gives the exit code 29, the low byte of `0xC000001D` (measured on 2026-12-11). Refused for now: `ExitProcess` with a fixed code on Windows only, which skips that handling but loses the stop of a debugger at the check, and makes the end of a failed check depend on the system.
- **A freestanding target keeps nil and the bare trap.** A build program that writes an EFI application compiles its workspace for `.Freestanding` (`compiler.workspace_create({system = .Freestanding})`), and the EFI writer refuses a workspace of a hosted system ([metaprogramming.md](metaprogramming.md), "The system of a workspace"). On UEFI the console of the firmware (`ConOut`) works only until `ExitBootServices`, and a handler cannot know whether the program has called it: a boot program such as `examples/modus_boot` calls it, then any call of the console fails. On Modus the contract gives a process no standard error that formula knows: the system record is a record of the system ("Constraints"), and the code of the system reads no implicit context. Such a program gives its own handler with `#context_default`, where it knows its console.
- **Compile-time code keeps nil.** The interpreters of `#run` skip the default of the system: a failed check of compile-time code is an error of the compiler at its place ([metaprogramming.md](metaprogramming.md)), as before.
- **What the other languages do**, measured on 2026-12-11 with Go 1.27.4, Rust 1.99.1 and Odin dev-2026-11, for an index out of its bounds:
  - Go writes `panic: runtime error: index out of range [5] with length 1`, then the stack of each goroutine with its files and lines, and exits with the code 2, also for a panic on another goroutine.
  - Rust writes `thread 'main' (3033223) panicked at probe.rs:7:71:`, then `index out of bounds: the len is 1 but the index is 6`, then `note: run with RUST_BACKTRACE=1 environment variable to display a backtrace`, and exits with the code 101. A panic on another thread writes its own text and ends that thread only; the process ends when `main` gives it on.
  - Odin writes `main.odin(13:27) Bounds check failed: 5 is out of range 0..<1`, then traps (`SIGILL`, 132). Its `assert` writes `runtime assertion: message` and its `panic` writes `panic: message`. Its division by zero and its `unreachable()` write nothing before the trap.
- Refused: **defaults in `std:os`**. The import graph must not determine which fields have system defaults.
- Refused: **the handler in the prelude.** The prelude is a text of the compiler, the same on each target, with no files of a platform.
- Refused: **a handler that the start writes in each program.** A program with no check would carry it; the walk of reachability adds it only where something can call it.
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
- **Fields or defaults added after declaration preparation.** A directive can already have read the published context. A later addition changes the meaning of that read. See [the workspace phases](metaprogramming.md).

## The state of the compiler

- **The compiler supplies the base field types.** `Allocator` and `Logger` each hold two `rawptr` fields, `procedure` and `data`. The `assertion_failed` handler takes the message and its `Source_Place` without a caller context.
- **The first call that exposes context determines the diagnostic.** Visit calls in their recorded order. When a caller gains a flag, revisit only its incoming calls. Earlier calls wait until the next round. The pending bit array preserves the order of a full scan, including cycles. Each flag changes at most once per procedure.
- **A `push_context` restores `r15` as a defer does.** The lowering keeps the old `r15` as an SSA value, and each exit of the block (its end, `break`, `continue`, `return`) sets `r15` to that value again. A procedure with a `push_context` keeps `r15` out of the allocation even when it reads no context at its entry. It changes `r15` and gives it back, as a callee-saved register needs.
- **assert and panic read the context** where a context is in force: they call `assertion_failed` when it is not nil, then trap. Where none is, they read the default context (section "A check with no context"). A failed bounds check does the same through `bounds_failed` of the prelude, written in formula: it builds `index 8 is out of the bounds 0..<8` (or `slice bound 9 is out of the bounds 0..=4`) on its stack and calls the handler with the place of the index. The other checks of the language (a division, `u.(T)`, `m.?`, `unreachable()`) do the same through `trap_failed` of the prelude, with a fixed message ("division by zero", "the union does not hold int") that the IR keeps with the place on the `Trap` ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "Decisions"). An index that the code checks marks the reading of the context, as an assert does. An index under `#no_bounds_check` (on its statement or its procedure) has no check, so it marks nothing: a procedure whose indexes all go unchecked keeps `r15` for its values. Before, the check marked each index, and the loops of `#no_bounds_check` lost a register.
- **A bounds check stays one instruction.** The backend jumps (`jae`) to a failure placed after the body of the procedure. The failure moves the index and the limit from the registers of the check to the arguments of `bounds_failed`, then calls it with the address of the place. A form with a branch and a call block in the IR was refused: it doubled the blocks of a procedure that indexes, and the liveness of the backend costs values × blocks. The interpreter calls `bounds_failed` from the same instruction, so `#run` gives the same message.
- **The place of a failed check is constant data.** Each place is one `Check_Place` of the prelude, 24 bytes in the read-only data, and the failure loads its address with one `lea` (`rodata_add_check_place`). Each check of the place, and each copy of it that the inliner makes, points at the same record. `trap_failed` gets its place in the same way. Before 2026-12-11 each failure wrote a `Source_Place` on its stack with twelve instructions, about 60 of the 107 bytes of a failure.
- **The record holds no address.** Each distance from the record to a string is an `i32`. The string lengths, line and byte column must also fit in `i32`.
  Each output copies the read-only data as one block, so the distances hold wherever the program is loaded.
  `bounds_failed` and `trap_failed` convert the record to a `Source_Place` only when a check fails.
  `Source_Place` exposes signed fields. Changing their type changes the meaning of differences between places and invalidates captured preludes.
  A real column past 2 GiB became negative for `#location()`, `#caller_location` and the handler.
  Formatting the number differently cannot repair a program that already read the wrong value.
  Check token coordinates once when accepting text, inserted code or a syntax graph. Skip the scan when the byte length proves the bound.
  File length alone cannot disqualify a source: a line break can reset the column before the next token.
  Diagnostic positions use `int`. EOF is never a call or declaration and can lie beyond the last representable token.
  The prelude reads each distance as a signed value. Refuse an out-of-range distance before publishing the record.
- Refused: **a `Source_Place` in the read-only data.** Its two strings are addresses, so each place gave two rebases, and the constant data of a module that holds a rebase stays writable until the load ([../infrastructure/outputs.md](../infrastructure/outputs.md)); `tests/dce_stack_rodata.fm` keeps the read-only data of a bounds check free of rebases. It also took 40 bytes for each place against 24.
- **The checks of one place share one failure in a procedure.** The inliner copies a check into a procedure once for each call of its callee. The first copy writes the failure. A copy with the same registers jumps to it; a copy with other registers moves its index and its limit, then jumps into the failure after its moves (`flush_bounds_stubs`). The check stays `cmp; jae`.
- Refused: **one failure for each place, shared between procedures.** A copy in another procedure still needs its moves and a `jmp rel32`, about 11 bytes, against about 20 for a failure of its own. On `src/driver` (826e2bb2) the gain is at most about 47,000 bytes of the 6.5 MB of release code (0.7 %), before the 780 shared failures that it adds. Those failures would be code outside each procedure: the unwinding tables of Windows, the frames of `--debug-info` and the sizes of the symbols would need a new kind of code, and the merge of the workers a new kind of patch.
- **`assert` and `panic` keep their stores.** They call the handler in the IR, with the place as a value on the stack, as each call that takes a `Source_Place` does. `src/` holds 17 of them.
- **The runner gives each call a copy of the default context**, as the entry of a thread will.

## Static replacement

Static replacement passes selected state as ordinary arguments. It adds no field to `Context`.
A context copy cannot capture a selection, and a context change cannot reset one.

See [scoped static replacement](program_properties.md#4-scoped-static-replacement) for the selection rules.

## Subtle points

- **Inlining keeps the analysis right.** `uses_context` is computed before inlining. An inlined procedure that reads the context makes its caller use it, and the caller was already marked by the call.
- **The interpreter of compile-time code** gives `#run` code a context too. Its allocator is the arena of the compile-time memory, and its logger writes to the messages of the compiler ([metaprogramming.md](metaprogramming.md)).
