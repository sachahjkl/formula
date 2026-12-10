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
| `assertion_failed` | `proc "contextless" (message: string, place: Source_Place)` | Called by `assert` and `panic`, with the message and the place of the call, and by each failed check of the language: a bound, a division, `u.(T)`, `m.?` and `unreachable()`. nil, the default, traps. After the handler, the code traps: it does not go on |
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
- **A `"c"` or `"contextless"` procedure** gets a context for the code after the assignment: a call of a procedure of the default form is allowed there. An `assert` there still only traps, as in a `push_context` of such a procedure.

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
- **assert and panic read the context** in a procedure of the default call form: they call `assertion_failed` when it is not nil, then trap. A `"c"` or `"contextless"` procedure has no context, so its assert only traps. A failed bounds check does the same through `bounds_failed` of the prelude, written in formula: it builds `index 8 is out of the bounds 0..<8` (or `slice bound 9 is out of the bounds 0..=4`) on its stack and calls the handler with the place of the index. The other checks of the language (a division, `u.(T)`, `m.?`, `unreachable()`) do the same through `trap_failed` of the prelude, with a fixed message ("division by zero", "the union does not hold int") that the IR keeps with the place on the `Trap` ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "Decisions"). An index that the code checks marks the reading of the context, as an assert does. An index under `#no_bounds_check` (on its statement or its procedure) has no check, so it marks nothing: a procedure whose indexes all go unchecked keeps `r15` for its values. Before, the check marked each index, and the loops of `#no_bounds_check` lost a register.
- **A bounds check stays one instruction.** Its `Source_Place` is constant data in rodata, and the backend jumps (`jae`) to a failure placed after the body, which loads the index and the limit from their places at the check and calls `bounds_failed`. A form with a branch and a call block in the IR was refused: it doubled the blocks of a procedure that indexes, and the liveness of the backend costs values × blocks. The interpreter calls `bounds_failed` from the same instruction, so `#run` gives the same message.
- **The runner gives each call a copy of the default context**, as the entry of a thread will.

## Subtle points

- **Inlining keeps the analysis right.** `uses_context` is computed before inlining. An inlined procedure that reads the context makes its caller use it, and the caller was already marked by the call.
- **The interpreter of compile-time code** gives `#run` code a context too. Its allocator is the arena of the compile-time memory, and its logger writes to the messages of the compiler ([metaprogramming.md](metaprogramming.md)).
