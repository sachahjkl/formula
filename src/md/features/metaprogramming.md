# Compile-time execution and the build program

## Purpose

A formula program runs formula code during its own compile: to compute a table, to generate code from a description, and to drive the build itself. The build program is a formula program: no second language describes a build. During the compile, the build program receives the messages of the compiler (a declaration was typechecked, a procedure was generated, a phase is complete), inspects them, and adds code. This is the form of Jai.

## Inspection at a call site

Recursive procedures and linked records need a stable reference when a name changes or a template becomes concrete.
`#this` binds to the checked procedure or the record whose fields are being resolved.
`#procedure_of_call` keeps the procedure symbol selected by the ordinary call checker.
The call and its arguments have no runtime effects. A symbol number identifies the target only during compilation.
Use a procedure address in scalar IR and a procedure relocation for each static field or element.
Repeated selections, imported constants, aliases and values returned by `#run` must all point to the same concrete procedure.
Keep the checked overload choice. Looking up the group by name loses that choice.
A run can read an aggregate before the ordinary value check binds its elements.
Use the field or element type to bind a requested procedure in the declaration's scope.
Keep the literal lazy. Lowering and image emission only read completed bindings.
The checker and the image writer read the same bound procedure or saved constant value.
Resolve aliases the same way for scalar and aggregate relocations. Only a nil procedure needs no relocation.
A call node names its callee. That symbol cannot stand for the call's result in static data.

An omitted `#caller_code` parameter binds the original call as a `Code` constant in each expansion.
Its text and source offset refer to the caller, even when the template comes from another module.
The parser keeps the span of each argument expression. The call's argument list preserves source order.
A named argument contributes its value expression without its label. An omitted parameter contributes no argument.
`call.arguments` projects these expressions as a constant array of `Code` values.
The file and node identify each expression, so nested calls need no second parse.
Indexing requires a constant: the compiler resolves the selected syntax before lowering.
A direct `#run` of an expansion needs storage for its parameters and temporary values.
The interpreter owns only the locals allocated while checking the operand.
The caller's runtime locals remain outside that range.

`#filepath` uses the directory of the same output path as `#file` to preserve path remapping.
The IR builder knows whether it serves the interpreter. It supplies `#compile_time` there so one checked body serves both executions.

## Constraints

- **The output is a function of the inputs, byte for byte.** modus names each module by its hash, and its build is reproducible (property 11 of modus). Compile-time code is a part of the compiler: it must not read a clock, a path that the build did not declare, the environment, or the schedule of the threads.
- **The compiler is a stage of the bootstrap of modus.** Compile-time code runs in the compiler, on a Linux host and as a module of modus. So it runs in an interpreter of the compiler, not as code of the host.
- **No cost when unused.** A compile with no `#run` and no build messages does not start the interpreter and does not stop at the barriers of the phases.

## The three forms

### `#run`: execute any code

`#run expression` runs the expression at compile time and puts its value in the program as a constant.
The destination gives untyped literals their context. A typed operand must satisfy the same assignment rule as the expression without `#run`.
Check the operand before execution so a rejected result cannot change a `#no_reset` global.
Apply this rule to typed module constants and generic record value arguments, including defaults.
If inference needs a record argument, evaluate the argument even if an earlier type query only inspected its operand.
An active probe can read a saved result. It cannot evaluate a new argument.
Resolve the declared type once. Use it as the operand context and check assignment before the interpreter converts the result.
An explicit `#run` in an `any` constant uses the same operand check as any other typed module constant.
If resolution of a compound literal type reports an error, stop evaluating the constant.
Leave cycles and pending dependencies to the declaration checker so it can retry them.
Use the type from the checker. The interpreter can store a value in a different representation.
An operator gives each operand a hint until overload selection. Keep the operand type so the operator can apply its own widening rule.
For an `any` destination, keep the concrete result type until ordinary boxing records its type and data.

```
crc_table_make :: proc() -> [256]u32 {
	table: [256]u32
	for i in 0..<256 {
		c := u32(i)
		for _ in 0..<8 do c = (c >> 1) ~ (0xEDB88320 & -(c & 1))
		table[i] = c
	}
	return table
}

CRC_TABLE :: #run crc_table_make() // 1 KiB of constant data
```

- **Any procedure** can run: with loops, pointers, records, arenas and the base library. The restrictions are on its inputs ("Determinism", below), not on its code.
- **The value** is any type with no pointer, or a slice or a pointer to memory that the run allocated: the compiler copies that memory into the read-only data of the program.
- **Typed names.** For `A: T: R`, resolve the named constant before linking its storage. Require the exact type `T`.
  A literal can own static storage without a folded value. A `#run` result can contain relocations.
  Keep the original owner in both cases. An integer copy loses the target of a relocation.
  Leave conversions to the ordinary initializer checks and keep the declaration busy during lookup.
- **Bit fields.** A named `#run` result already holds the bits in storage order. Keep both words of a 128-bit result in read-only data. A field selection and a local copy must read the same bits, even across bit 64. Smaller results fit in a register.
- **The order.** A `#run` needs the typecheck of the procedures that it calls, and their IR. The compiler typechecks and lowers them first, on demand ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").
- **Constant dependencies.** The checker tracks the whole value and the selected fields or elements of a constant as separate requests.
A read cycles when it needs an active request. A read of a different field or element can finish independently.
In interpreted IR, a read of an inactive aggregate uses its normal initialization order.
If the aggregate is active, a projection requests the selected initializer only when execution reaches the read.
The checker folds the initializer in its declared type. The same request supplies integer, float and aggregate readers.
Use the indices computed by the running procedure. Do not retry the procedure after this read.
Taking an address still requires the aggregate. If materialization fails, stop the run without reading or folding the initializer again.
Check the first direct call reached by a constant initializer before it runs. If its body needs another constant, resolve that constant on the same declaration stack and retry the check.
Select the call by executing the operand in order. Never prepare a body from an untaken branch.
Only a prefix without effects can restart. Checking a body that executes another run also ends this prefix.
An ordered initializer can require a projection after an effect. Save the [run state](../infrastructure/state_machines.md#5-a-run-of-the-interpreter) until that projection can continue.
A nested run at the execution limit fails without publishing a value.

The interpreter only lowers a procedure after its body check succeeds. A later `#run` that calls a procedure with a failed body check stops at the same failure.
An unfinished or invalid dependency blocks the run. Its checker owns the diagnostic, including a cycle that it reports later.
If execution fails without a diagnostic or a blocked dependency, report the failure at that `#run`.
Errors in other declarations do not suppress this diagnostic.

### `#insert`: generate code

`#insert` takes a compile-time string or a `Code` value and puts its declarations or statements at its place.

```
Fields :: string.["x", "y", "z", "w"]

Vector4 :: struct {
	#insert #run fields_text(Fields, "f32") // "x: f32, y: f32, z: f32, w: f32,"
}

swap_all :: proc(a, b: ^Vector4) {
	#insert #run for_each_field(Fields, #code { a.$F, b.$F = b.$F, a.$F })
}
```

- **`#code { ... }`** gives a `Code` value: the parsed tree of the block, before the typecheck. A procedure takes it apart and builds a new one with the procedures of the source module `compiler`.

### Inserting code in a procedure

`#insert(expression)` ends at its closing parenthesis. Surrounding operators
and call arguments belong to the containing expression. An unparenthesized
operand extends to the end of its expression.

A `Code` parameter of an `#expand` procedure holds a compile-time value.
Resolve it once per expansion and bind it as a constant, without a runtime
argument slot. Each insertion checks a separate copy of the fragment.
Each copy runs when control reaches it. Quoting does not run the fragment
or bind its names.

Resolve the inserted names in the lexical scope and file of the insert.
Keep an expansion hygienic. To select a caller binding, put a selector on an
explicit `Scope` parameter in the fragment. Report errors at the quoted
source, even if it is in another file. Iterator bodies are different: they
bind in the caller's scope with the iterator's value and index aliases.
- **A string** is parsed at its place, as if it was written there. The compiler writes it to a generated file, and a fault in it names a line of that file ("The place of generated code", below).
- **No macro of the text of the source.** `#insert` works on whole declarations, statements and fields, never on a part of a token.

### The build program and its messages

The build program is the `#run` of a procedure that creates a workspace, gives its options and inputs, and reads its messages.

An incremental build program can change a declaration before the compiler checks it.

```formula
#module build

#import "base:compiler"

#run build()

build :: proc() {
	workspace := compiler.workspace_create({mode = .Modify})
	assert(compiler.workspace_begin(workspace, "program.fm"))

	for {
		message := compiler.message_next(workspace)
		switch message.kind {
		case .Parsed:
			declaration := message.declaration
			if declaration.name == "BUILD_LABEL" {
				assert(compiler.declaration_replace(declaration, "BUILD_LABEL :: \"instrumented\""))
			}
		case .Complete:
			assert(message.result.ok)
			return
		case .Typechecked, .Phase, .Output:
		}
	}
}
```

## Workspace data in a build program

`global_place` reports a location only for a module global retained in the output. A declaration alone does not reserve storage. Otherwise a discarded runtime global such as `linux_slots` can create a spurious module import. Two procedures can use the same local name. A lookup by name cannot identify their static storage.

The checker gives `@(static)` and `@(thread_local)` locals global storage symbols. These symbols keep the local name and declaration node for their lexical identity. Only the body checker checks that declaration. An early `#run` or a body retry can create storage before the next module pass or declaration wave. Module passes skip this storage. Neither workspace mode gives it a declaration message or a modification window.

The public snapshot carries deterministic type sizes, alignment, procedure
ownership, source spans and resolved imports. A type without a finished layout
does not force layout during a parsed message. Native profiling and inspection
use the same symbol indices; timing never changes a build result.

The same build program can check several roots. Creation takes optional settings for the system, mode and collections.
An explicit workspace system takes precedence. Otherwise, each child inherits the parent target.
Apply the same rule to a workspace created directly for inspection or typing replay.
The loader, `target.OS` and `#config(TARGET_OS, ...)` must agree before the first import.
Keep the short call for the default configuration. A check or compilation returns a Build_Result. Its ok flag reports
success. Diagnostics survive failure. A build program reads typed records, never the rendering for a terminal or JSON.
Keep the diagnostic severity, rule, source span and related notes, including the distinction between deletion and no edit.

Each message carries its own payload. A later call cannot change the previous message. The final message carries the
result. An edit still requires the declaration of the current wave. A reference identifies the workspace and the run;
reusing a workspace must not silently redirect an old reference. A type in the child is not a typeid of the parent.
Copy only the public data into the build program. Keep type fields and output bytes available on demand. A result must
not borrow strings from a cleared child arena. Use the existing constant object and interpreter machinery for records.
When a constant object stores a string or cstring, copy its backing bytes and a trailing NUL into the receiving program.
The interpreter can keep those bytes as a lookup key after the child exits. For a file already owned by the receiving
program, reuse its terminated storage and keep the view offset in the relocation.

```formula
#module build

#import "base:compiler"
#import "std:binary/elf"

#run build()

build :: proc() {
	workspace := compiler.workspace_create()
	result := compiler.workspace_compile(workspace, "program.fm")
	assert(result.ok)
	assert(elf.write(workspace, "main", "app"))
}
```

Use `workspace_check` if the build program needs declarations and diagnostics without machine code. Iterate over
`result.declarations` to read each declaration. Use `compiler.fields(declaration.type)` to inspect a checked
struct's fields. Output metadata is in `result.output`, `result.procedures`, and `result.foreign_imports`.
Binary writers can still read image bytes and relocations from the workspace.

## The messages

This table describes the messages planned for the multi-output API. See [The state of the compiler](#the-state-of-the-compiler) for the current payloads.

| Message | When | What the build program reads |
|---|---|---|
| `File` | A file of an input is read | Its name, its hash, its count of lines |
| `Parsed` | A wave of declarations is parsed, in the modification mode only | Each declaration and its `Code` tree, before its typecheck |
| `Typechecked` | A wave of declarations has its types | Each declaration: its name, its source module, its kind, its type, its attributes and notes, its `Code` tree with the types |
| `Generated` | A wave of procedures has its machine code | Each procedure: its size, its count of instructions, its stack frame. Read only |
| `Phase` | A phase ends for the whole workspace | `Parsed_All`, `Typechecked_All`, `Generated_All`, `Written` |
| `Output` | The code of one output is placed | Its name, its segments with their bytes, the symbols, the relocations, the line rows, the types and the variables for the debug information |
| `Error` | A diagnostic | Its place and its text. The build program can count it, not hide it |
| `Complete` | The end | The counts and the time of each phase, for the measures |

- **What the build program can add.** Text or `Code` with `text_add` and `code_add`, before the phase `Generated_All`. A new source module or file with `source_module_add`. In the modification mode, the changes of "The modification mode".
- **What it cannot do in the addition mode** (the default). Change or remove a declaration that exists, or change the body of a procedure. The modification mode allows some changes, in two windows ("The modification mode", below).
- **The filter.** `intercept` names the kinds of messages. A kind that is not named costs nothing: the compiler does not build the message and does not wait.

## The phases and the waves

The compiler works in parallel, so the order in which declarations finish their typecheck changes from one compile to the next. The messages must not show that order. So the compiler delivers them in waves:

1. **A wave** contains the declarations ready for delivery. Collect their indices in file order and in registration order within a file.
2. **The build program reads the wave** one declaration at a time. A queued addition cannot change that list.
3. **`Typechecked_All`** returns control to the build program when no more declarations are ready. All additions pending at this boundary start one more round. The calls run within the interpreter's step budget. A fixed round count rejects finite generators and makes their outcome depend on internal retries in modification mode. Before `workspace_begin`, additions join the initial source. During checking, queue them until the next `Typechecked_All` boundary. From `Generated_All` onward, `code_add` returns false.
4. **Declaration preparation closes [the context](context.md)** before directives execute. In modification mode this follows `Parsed_All`. Fields and default declarations added before `workspace_begin` participate. A later `#insert`, a branch selected by `#run` or a later wave cannot add either. Only the value of an existing default can wait.
   If a field type prevents publication, a started workspace returns `Complete` with the original error. It sends no typechecked declarations or output.

An accepted addition belongs to the build. If the scanner or parser rejects it, finish with the original diagnostic.
The offset in `<code_add>` refers to the pending text, including the newline between additions in the same round.
A rejected replacement stays local to the edit. A storage error ends the build in both cases.
Report the source of the diagnostic even when the error prevented the creation of a file or a syntax tree.

File-level `#if` and `#insert` can be the only declarations in an addition. They have no symbol to mark as waiting.
Visit them even when the symbol count stays fixed. Only the selected branch participates.
Keep an unresolved directive open until an addition or a closed modification wave can supply its input.
Record a branch choice or generated file once. A retry must skip completed work, including its `#run`.
A declaration can need the same value more than once, during folding, validation and a later workspace wave.
Keep the original result and type before conversion. If a scalar fold needs a different kind, reject that fold without running the expression again.
Publish the type that the numeric fold produces for an inferred constant. An untyped operand takes the type of its typed peer.
Carry floating-point types with the operands, including across suspension. Do not execute a run to discover its type.
Keep a completed `#run` on its expression node. Separate calls and specializations must keep separate effects.
Keep a terminal interpreter failure and its diagnostic for the same concrete call. A retry reads the failure without executing the call again.
Probes, suspended requests and provisional checker diagnostics do not publish a terminal failure.
Use one concrete site for a saved failure and for a suspended execution. Its syntax identifies a fixed binding or a specialization.
A computed array also identifies the site by its backing object and current element. The index of a runtime loop still cannot cross into `#run`.
The interpreter also matches the owning request and the entry procedure before it resumes.
An array dimension needed by `len` is a real dependency, even when the operand is a literal or a projection.
Resolve that dimension in the normal checker so the result and its retained effects become visible together.
Do not use a speculative value check to find a fixed length. Read the operand's layout without evaluating its elements or index.
Apply the same rule to module and local constants. Check the operand's types, including its index, even when its value is unused.
Discard the annotations of a type inquiry before checking a view for its value. Keep completed runs that determined its type.
A view can still need its bounds or backing value.
Use the same container type for layout and value checks of an index through a pointer.
For one-argument `min` and `max`, recognize a type operand before resolving it. A recognized type can require a dimension before it yields a numeric type.
In a procedure, a scalar fold can finish a `#run` before the checker knows the rest of a condition.
Use that result when checking the operand and when resuming the body. Bind local constants again from the saved result.
Only reuse nodes with fixed bindings. A shared template or computed element can change value between evaluations.
Argument inference and overload selection can visit an argument several times.
A procedure call supplies its result type before the surrounding call chooses an overload.
The outer call keeps a list of the procedure calls checked inside its arguments, including calls inside conversions and operators.
A candidate reads their results. Rechecking the entire tree at each level makes the cost exponential in the nesting depth.
Clear those marks on every exit. A later workspace wave can change the bindings. Untyped literals still take the selected parameter type.
A generic overload probe borrows the operand. Restore its annotations on exit, including completed runs and links to expanded calls.
The probe can read a completed `#run` argument when a parameter requires a constant. It cannot evaluate a new `#run`.
Build the selected instance outside the probe. A trial cannot publish a `#run` effect or leave the instance in the cache.
For a call or a procedure value, match the final signature after `#modify` and `where`. Only the winner owns defaults and a body.
An expansion follows the same rule as a procedure call. The candidate reads the result type without entering its body again.
An expansion owns a copy of its body. Each unrolled iteration has its own nodes.
Reuse results in the same copy. Separate calls and iterations must still evaluate their own expressions.
A record layout can run a procedure before the global declaration pass. Resolve the type of a referenced global on demand.
The same layout can take a procedure as a value before the signature pass. A direct call, a value and a local alias
request the same declared signature, including its ABI. Never store an unresolved signature in a local binding.
An unevaluated operand yields to the declaration type stack. A running initializer can start a nested signature check.
Only the call needs the body. Taking a procedure as a value cannot execute its defaults or publish its body.
When additions stop, resolve outstanding directives with the same diagnostics as a direct build.

A mutable global needs its initializer. A procedure needs both its parameter defaults and its body.
Track these waits separately. Finishing one check cannot publish a declaration that still needs another.
Retry only unresolved values after new declarations or a modification wave. Keep completed `#run` results across retries.
For a generic procedure, check a default with the type and value arguments of that instance.
The default of a local procedure can also name constants captured where the procedure was declared.
Keep completed defaults when a compile-time call checks an instance before the general pass over declarations.
An omitted argument requests its default during call checking. The request uses the concrete signature and the declaring scope.
Lowering reads the checked expression. A second check during lowering can suppress its errors or repeat a compile-time effect.
When additions stop, check outstanding values with waiting disabled. Report the error at the original expression before generation.

The cost of a barrier is the wait of the threads for the slowest unit of the wave. The compiler makes a wave at the end of each phase, and inside a phase only when the build program intercepts the messages of that step.

## The place of generated code

A `Code` value carries the origin of its tokens. Generated text has its own syntax tree.
Keep the originating file, module and insertion site so lookup and diagnostics use the right scope.
A repeated check can reuse a fragment only when both the text and the source location match.
Two insertions with the same spelling can see different declarations.

A scanner or parser error in a batch of additions identifies `<code_add>`.
The source span refers to the whole batch, including separators between calls.
A rejected replacement leaves the original declaration available to the build program.

## The modification mode

The build program has two modes, which `Workspace_Options.mode` selects:

| Mode | Option | What the build program can do |
|---|---|---|
| Addition | `.Add` (the default) | Add source text to the root module |
| Modification | `.Modify` | Add text and edit the declaration in the current message |

The modification mode exists for instrumentation and for rewrites over a whole program: count the calls of each procedure, add a check at the entry of each export, replace a procedure body with a generated one. Jai allows the same.

### What changes, and when

An edit must name the declaration in the current message. A later message closes the previous edit window.
On refusal, `modification_refusal` explains which condition failed.

| Window | Message | What the build program can modify |
|---|---|---|
| Before typechecking | `Parsed` in modification mode | Remove or replace the declaration, or replace its procedure body |
| After typechecking | `Typechecked` in modification mode | Replace a procedure body while preserving its signature |

- **The procedures:** `declaration_replace(declaration, source)` and `declaration_remove(declaration)` in the `Parsed` window; `body_replace(declaration, source)` in both windows. `declaration_body_source(declaration)` reads the current body.
- **A new body is typechecked again**, against the type that the declaration keeps. A fault in it names its place by the rule of "The place of generated code".
- **Two modifications of one declaration in one wave** apply in the order of the calls. The build program runs on one thread, so that order is fixed.

### Why the windows are fixed

A modification is deterministic only if no other unit used the old form before it. The parallel typecheck does not give that guarantee alone:

- **The type of a declaration** is read by each user as soon as it is ready. So the type changes only before the typecheck of the declaration starts: the window `Parsed`, with the typecheck of the wave waiting for the build program.
- **The body of a procedure.** In modification mode, `#run` waits for the `Typechecked` wave of a modifiable declaration to close.
  A procedure literal belongs to its enclosing expression. It has no separate declaration message or modification window.
  The procedure list of the image still includes the literal. Inlining and context analysis start after `Typechecked_All`.
- **A later window is refused.** At a later wave, a `#run` can have executed the old body or not, depending on the schedule. A modification there makes the output depend on the schedule.

### How a reader sees a modification

An accepted edit needs the complete replacement text and both BLAKE3 hashes, including the hash of empty text after removal.
A window or syntax refusal leaves the workspace usable. A storage failure ends it with E5004.
Publishing a partial record or a shortened procedure name makes the build result disagree with the source or the image.

- **The build record** holds one entry for each modification: the declaration (source module, file, offset, name), the window, the kind (replace, remove, body, attributes), the BLAKE3 hash of the canonical encoding of its `Code` tree before and after, and the place of the call in the build program. A recipe of modus keeps the build record with the outputs.
- **The code that runs has a place.** A body built from a `Code` value points to the source of the build program; a body built from a string points to its generated file ("The place of generated code"). So a debugger shows the code that runs, not the replaced body.
- **The log** has one line for each modified declaration, with its name and the place of the call.

### The cost

- **The addition mode pays nothing** for this mode.
- **The modification mode** adds one barrier for each wave of `Parsed` messages, and `#run` waits for the close of the `Typechecked` wave of each procedure that it executes. The time of each wait is in the message `Complete`.

### The test that breaks it

A workspace in the modification mode holds `f :: proc() -> int { return 1 }` and `K :: #run f()`. The build program replaces the body of `f` with `return 2` in its `Typechecked` wave, and records a second replacement of `f` at `Typechecked_All`. Compile it with 1 thread, 16 threads, and `--schedule-seed=N` for 100 seeds. Each compile must give `K = 2`, refuse the second replacement with the same text, and write the same build record, log and outputs.

## Determinism and `--impure`

Pure `#run` is the default. What pure compile-time code can read:

- **The files of the inputs.** The build program names each input with `input_file` or `input_folder`. The compiler records the path and the BLAKE3 hash of each file it reads. A recipe of modus gives the inputs by hash, so the record of the compile names exactly what it read. `#load("name")` reads a path from the folder of its file, `..` allowed, as in Odin (decided by the owner on 2026-12-02, so the translated code of modus reads its resources unchanged); its value is a constant string, and a variable with no type that it starts has the type `[]u8`, as in Odin (`kernel_file := #load(...)` of the boot program of modus); the record of each file that it reads, with its hash, comes with the cache of modules.
- **The options, the source and the messages.**
- **Its own memory.** Each run has an arena of the interpreter. A pointer of compile-time code is an offset in that memory: it never shows an address of the host.
  A folded pointer argument can also carry an explicit number for a conversion. Keep its target bits only outside the reserved ranges for frames, data, the allocator and procedures.
  A number in those ranges can alias an unrelated allocation or procedure. Require a relocation there, even before the run allocates its first frame.
  The target layout fixes the data range. Host page commitment and scratch limits affect allocation only.
  Windows initially commits no pages, so the length of the host buffer cannot define the end of that range.
  Passing a number grants no storage. Loads, stores and pointer results still need their usual checks.

What pure compile-time code cannot read: a clock, the environment, a path of the host that is not an input, the network, a foreign procedure, a raw system call, a random source (a seed in the options gives a generator of the base library), the count of threads, the order of the work. Attempting a foreign call or raw `syscall` without `--impure` stops the compile with a diagnostic stating `--impure` is required.

### Opt-in `--impure` build programs

Passing `--impure` (for example `formula build --impure examples/visualiser`) opts out of the pure sandbox for interactive host tooling such as a live compilation visualiser (`src/commands/build.fm`, "Build-script mode"):

- **Build-script mode belongs to executable builds.** A pure executable build with a top-level `#run` and no `main` runs the build program during checking and writes no executable. An object, IR, or module build continues to its writer after the same check. Checking executes each top-level `#run` once.
- **Native execution replaces checking-time execution for a build script.** `build --impure` requires executable mode, a top-level `#run` in the root module, and no `main`. It cannot build a test runner. `check --impure` checks the source without executing the top-level statements.
- **A build program becomes a program of the host.** When the root module has top-level `#run` statements and no `main`, the compiler writes an entry that runs those statements in their order, builds an executable for the host with it, runs that executable, deletes it, and exits with its code. The statements do not run in the interpreter then (`run_top_level_runs_in_list`), so they can call foreign procedures and make system calls.
- **Host OS identification.** `compiler.HOST_OS` and `target.OS` share `target.Os` so programs can compare them directly. A pure build always reports `.Unknown` for the host to keep its output independent of the build machine. With `--impure`, the host comes from the running compiler, even when the program targets another OS. Keep `Workspace_System.Default` separate: it inherits the parent target.
- **Modus recipes never pass `--impure`.** Pure reproducible builds remain the uncompromised default.
- **Not built:** a native `#run` in the compiler process (machine code mapped writable, then executable, with the procedures of `base:compiler` bound to the live compiler). Until 2026-12-11 this section described it as built; `src/` has no such code. The interpreter of the IR ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "Step 5") runs the same IR that such a mode would compile.

What it can write: only the outputs that `output_place` names, in the folder of the outputs, and the messages of the log. A recipe of modus takes the outputs as a tree.

The test that breaks the design on its first day: compile the same workspace with 1 thread, with 16 threads, and with 16 threads and the option `--schedule-seed=N`, which shuffles the order of the work queue with a seed. The outputs and the log of the build program must be the same bytes for each N.

## The interpreter

References returned by a `#run` keep their program symbol or backing allocation. Two views of the same byte keep the same address in subsequent runs and in native code. Writes to ordinary globals during a run do not change their native initial values. See [Results as constant data](../infrastructure/one_ir.md#results-as-constant-data).

An expression `#insert` has two parts: the source operand and the expression parsed from that source. Both count towards the nesting limit. Constant folding follows the checked expression in its generated file. Running the original insert again would ask the interpreter to fold the same node indefinitely.

- **It runs the SSA IR of the compiler** ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "The IR"), after the same front end and the same lowering as the machine code. So a procedure has one meaning: there is no second front end for compile-time code.
- **Its memory model is the target:** little-endian bytes and the layout of each target type, including the width of stored addresses. The interpreter uses host floating-point operations.
- **A load or a store through a pointer reads the place as bytes of the layout when the place holds a value of another type**: a byte of a buffer, a field. `unaligned_*`, `volatile_*`, `atomic_*` and `read`/`write` take this one path (`ct_pointer_load`, `ct_pointer_store`). A place of the type of the pointer keeps its value whole, with the addresses that it holds. A union is its variant, then the tag of its layout. Until 2026-12-10 `volatile_*` and `atomic_*` took the cell as a value of the type of the pointer, so through bytes they read and wrote one byte, and a union went to bytes as nil.
- **`transmute` between two types of one size where one is no scalar reads the bytes of the layout of the value as the target**, as the code does: a union and bytes, a record and an array or an integer, bytes and an integer (`ct_eval_expr_transmute`). Between two scalars it converts the value. Until 2026-12-10 a pair that the interpreter did not know kept the value of the source, so `transmute(u32)[4]u8{...}` gave 0 (`tests/run_transmute_shapes.fm`).
- **An untyped integer holds 128 bits.** A value of the type `untyped int` keeps the high half of its two's complement in `int_hi`, also when the value fits in 64 bits: 0xFFFFFFFFFFFFFFFF is the low half all ones and the high half zero, -1 is both halves all ones. So an operator between two untyped integers, and a unary operator on one, works on 128 signed bits, and the conversion to a type reads the two halves. A typed integer of 64 bits or less keeps its value in `int_val` alone; an operator between an untyped integer and such a value works on the 64 bits of that type. Until 2026-12-10 an untyped integer that fit in 64 bits kept only `int_val`, so 0xFFFFFFFFFFFFFFFF and -1 had one form: where no type was expected, `0xFFFFFFFFFFFFFFFF * value` of a `u128` multiplied by 2^128 - 1 (`tests/run_untyped_wide.fm`, found by `formulatool fuzz`).
- **A loop over a place reads it at each step.** `for element in array`, where `array` is a variable, a field or an element of one, or a dereference, reads the element of each step from the place, as native code does, and gives the loop variable a copy of it: a write of the body to a later element shows when the loop reaches it. Another iterable, a constant or the result of a call, is evaluated once. Until 2026-12-10 `#run` evaluated the array as a value, a copy, before the loop (`tests/run_for_in_place.fm`, found by `formulatool fuzz`).
- **Addresses survive byte copies.** A pointer or view written to bytes and read back must still identify its target.
  `tests/run_address_in_bytes.fm` checks `transmute` and `mem_copy`.
- **Each access checks its range.** A fault stops execution before the run can publish its result.
- **The IR interpreter keeps explicit call frames.** Resuming at the next instruction preserves reads made before a call and effects inside it.
  Procedure depth, IR steps and nested interpreter entries have separate limits. See [calls as data](../infrastructure/one_ir.md#calls-as-data).

## The state of the compiler

Field validators pass `type_info(T).fields[index].location` to `compiler.error`. See [field metadata](field_metadata.md).

- **`#run` executes during checking.** A newly reached procedure needs its checked body before lowering. An untaken branch cannot trigger a call.
- **A polymorphic procedure runs its checked instance in `#run`.** Only the checker unrolls `#for` and runs `#modify`, so the interpreter runs the instance that compiled code runs. Before a `#run` expression runs, the checker checks each of its calls that names a polymorphic procedure, as callee or as argument, as a body checks a call (`ct_check_polymorphic_calls`): this makes the instance. In a body, that check sees the local constants and adds no call to the procedure. A procedure that the expression calls is checked before it runs, so its own calls hold instances. A call in a generic body that the interpreter runs holds none, so the interpreter takes the instance from the cache of the checker by the bindings of the call (`ct_checked_poly_instance`); a procedure with `#modify` runs its instance only when the call holds it, as the clause rewrites the key of the cache. If no instance exists, the generic body runs, except when it holds a `#for`: then the `#run` fails at its place, with the name of the procedure. *Refused:* a second unrolling of `#for` in the interpreter, which would have to give the same nodes and facts as the checker. *Refused:* run a generic body with its `#for` skipped, which gave a wrong value with no error.
- **`#insert` of a string works at the level of the file and in a body.** At the level of the file, the inserts run after the collection of the declarations, in the order of the files. Their declarations join the source module, and a generated file can insert again. In a body, the statements share the scope and the defers of the insert. Each check of the body parses the text again, so each instance of a polymorphic procedure has its own nodes. Generated code sees the imports of the file of its insert, and imports nothing itself. `#insert` inside a record comes later.
- **`#insert` of a `Code` parses the tokens of its block again** at each insert, as new nodes with the places of the source: a fault names the line of the `#code` block, and two inserts, or two instances of a polymorphic procedure, have their own nodes. `Code` is `distinct u32` in the prelude; its value is the node of the block, a value of the compile only. The procedures that take a `Code` apart and build one (`compiler.code_*`) come with the build program.
- **`base:compiler` runs at compile time.** A workspace compiles a root inside the build program. `output_write` writes only in the `--out` folder (`build/out` by default) and refuses names with `..`. A command without an output folder runs the build program and reports the same errors. In that case `output_write` returns `true` without writing.
- **Direct checks and compilation.** `workspace_check(w, root)` checks the root and its imports without emitting code. Both direct calls return a `Build_Result`. `code_add(w, source)` adds text to the root module. Each direct compile starts again from the sources and the added text in order.
- **Declaration order.** A workspace reports files in load order and symbols in registration order within each file. Registration can interleave files. Count eligible symbols by file, prefix the counts, then scatter symbols in registration order. Scanning every symbol for each file made report collection quadratic.
- **Incremental messages.** After a successful `workspace_begin`, the build program calls `message_next` until `Complete`.
  `Parsed` and `Typechecked` carry a declaration. `Phase` carries the boundary. `Complete` carries the result, including diagnostics on failure.
  A successful workspace generates code once, after the last round.
- **A missing name waits.** Retries preserve completed dependencies and effects. The last check diagnoses unresolved names with waiting disabled.
  See [message rounds](../infrastructure/units.md#message-rounds) for progress, diagnostic ownership and `message.checked`.
  In `examples/commands`, `main` uses `COMMANDS` and `run_command` before the build program generates them.
- **A procedure group waits as one declaration.** Publish its flattened list only when all names, nested groups and concrete signatures are ready. A later member can change the winner even when an existing member matches. Keep generic members lazy. Reject a recursive group on the active path.
- **A bare alias can delay a procedure group.** If the alias waits for its target, the group cannot know its member's kind yet. If the target never arrives, report the missing name at the alias. If the target is present and neither a procedure nor a group, report an invalid member at the group.
- **A terminal member error ends dependency checks for the group.** Continue reporting invalid or missing members. Leave the types of other declarations to their own checks so a failed dependency cannot discard an error already found in this group.
- **A wait belongs to the unfinished check.** Retain published types, completed defaults and saved `#run` results.
  An incomplete attempt cannot publish its body, diagnostics or speculative bindings. Its readers must wait too.
- **Parallel waves and declared inputs.** An incremental workspace checks speculative body waves in parallel and checks waiting units in deterministic order. `compiler.input_file` and `compiler.input_folder` restrict pure workspace `#load` reads to declared paths. The built-in standard library can read its own bundled resources by relative path, including the export lists that the default Windows allocators need. Both the source and the resource must stay inside the built-in library. A project that replaces `std:` must declare its inputs. `result.inputs` lists the normalized paths and 64-character BLAKE3 hashes for source and `#load` files in path order. Cache manifests track `#load` files and invalidate the cache on edits. `--schedule-seed=<N>` changes the worker queue order to verify that outputs remain byte-identical.
- **The system of a workspace.** Resolve `.Default` from the parent's build target, even under `--impure`. The child receives the same system name in `target.OS` and `#config(TARGET_OS, ...)`. An explicit system overrides both. Match `Workspace_System` members by name: neither declaration order nor the values of `target.Os` define the mapping. `compiler.workspace_system(w)` reports the selected system before and after compilation. Reject an unrepresentable system instead of reporting Linux. Set `.Freestanding` for EFI so the image omits the hosted failure handler.
- **A build program reports an error with `compiler.error(place, message, help)`**: an error of the compile at `place`, a `Source_Place` that a writer takes with `#caller_location`, in the form of [diagnostics.md](diagnostics.md), with `help` as its `help:` note (none when it is empty). The run stops there, so the `assert` around the writer gives no second error. It returns `false`, so a writer writes `return compiler.error(...)`. Before, a writer returned `false` with no reason, and the build program stopped on its `assert`. A `Source_Place` of the call of a writer comes from its parameter `place := #caller_location`: in a run, as in compiled code, it is the place of the call. Before 2026-12-11 the interpreter evaluated `#caller_location` where the parameter declares it, so a writer named its own declaration. The head of the error moves from the `(` of the call to the start of its callee, as a diagnostic places its head.
- **A workspace of rounds checks the defaults of the context** in its first round, as pass 3.5 of `check_program` does (`check_context_default_values`), because the start of its program lowers them. Before 2026-12-11 a workspace of `workspace_begin` never checked them, so a start that wrote a default refused `main`. The default of `assertion_failed` of the system, which each workspace of Linux holds, showed it in the mode of modification of the step `cli`.
- **Modification mode.** Create the workspace with `compiler.workspace_create({mode = .Modify})`. Pass the current message's declaration to the edit procedure. If an edit fails, read `compiler.modification_refusal(w)`. `result.modifications` describes applied edits and their before and after BLAKE3 hashes. In this mode, `#run` waits for a called procedure's `Typechecked` wave to close so it always sees the replacement body.
- **A run uses virtual target addresses.** The checker commits the result and `#no_reset` storage together after success.
  An ordinary global keeps its program initializer. A returned pointer must identify live storage.
  See [results as constant data](../infrastructure/one_ir.md#results-as-constant-data) for views, shared objects and cycles.
- **Measure** (2026-12-02, host load about 100 on 16 threads): `fib(27)`, about 830,000 calls, takes 0.11 s of user time in the compiler built by clang `-O2`, and 2.2 s in the compiler built by chibicc.

## First-class compile-time scopes and `#expand`

Procedures marked `#expand` expand inline at the call site with full hygiene by default: local names inside the macro never capture bindings in the caller. When a macro needs controlled access to a caller's lexical bindings, it receives a compile-time `Scope` parameter defaulted to `#scope_caller`:

```formula
alpha :: proc(c1 := #scope_caller) #expand {
	value := 19
	beta(c1)
}

beta :: proc(c1: Scope, c2 := #scope_caller) #expand {
	result := c1.value + c2.value // 23 (main) + 19 (alpha)
}
```

- **Composable across arbitrary nesting**: passing `c1: Scope` through `alpha` into `beta` distinguishes `main`'s scope from `alpha`'s scope without fragile one-level backtick escapes.
- **Compile-time-only type**: `Scope` exists only during `#expand`, `#run`, and `#insert` checking. Storing a `Scope` in a runtime struct or returning it from a runtime procedure is a compile error.
- **Exact-scope vs upward lookup**: `c1.name` resolves by walking upward from `c1`; an explicit local-only form (`c1.#local.name`) checks only `c1` itself so a missing caller binding never silently resolves to a module global.
- **Parallel determinism**: `#expand` and `Scope` only read and bind inside the calling procedure body, never mutating external top-level declarations, so parallel unit typechecking stays deterministic.
- **Parameter defaults use assignment rules.** Check each omitted default in the declaration's scope with the concrete parameter type. Record boxing and the failure status of `or_return` before lowering the argument in the caller.
- **Each expansion owns the value of its defaults.** The non-polymorphic declaration checks the expression without executing its `#run` operands. Each concrete call that omits an argument executes its copy. Type queries and probes check without executing the copy. If a dependency waits, resume with the same copy so completed runs keep their values.
- **A default cannot depend on itself.** Use the declaration's expression and the concrete polymorphic arguments to detect a cycle across expansion copies. A different specialization can still reach a base case. Reuse the ordinary default-cycle diagnostic.
- **`return` and `or_return` leave the expansion, not the caller.** The checker types the body against the results of the `#expand` procedure, so `return` gives the results of the expansion, and `or_return` gives the failure as its last result (false for a `bool`) with the named results before it; the code of the caller goes on after the call. Each leaves after the defers of the blocks of the body; a `defer` at the top of the body belongs to the block of the caller ([data_oriented_constructs.md](data_oriented_constructs.md), "Caller-scoped `defer` inside `#expand`"). Reason: a hidden return from the caller would make one call of an `#expand` procedure end the procedure that calls it, with a result that the checker never checked against it.
- **Named results inside an expansion follow the ordinary return rules.** Before running inner deferred actions, publish explicit return values or the propagated failure to the corresponding named results. Capture the outgoing values and the error decision before cleanup. Later writes change what subsequent deferred actions read, but cannot change the captured result. Keep top-level deferred actions in the caller's scope.
  A single 128-bit integer result occupies two words. Capture both in the expansion result slot and make both available to deferred actions before the caller reads the result.
  Nested expansions keep separate named results. Forwarding a call with `return` copies all its results. On failure, `or_return` propagates only the status and preserves the enclosing expansion's earlier named results.
  `first_named_ret` records the local count before result allocation. Publication adds the body’s local offset even for an empty range.
  This preserves the serial position when an unnamed inner expansion follows locals in the enclosing body.

## Refused forms

- **Native execution of compile-time code** (generate x86-64 for it and call it in the process of the compiler). It runs faster, but it gives compile-time code the addresses of the host and the whole memory of the compiler, and it needs executable memory, which a module of modus does not get by default. It is a possible later step if a measure shows that the interpreter takes more than 10% of a build of modus (`ROADMAP.md`, "Maybe").
- **A second language for the build** (a script language, a file of rules, a `Makefile`). The build program is formula, with the types and the tools of the language.
- **Messages in the order of completion.** They give a different log and different generated code at each compile.
- **A modification at any time** (any wave, any part of a declaration). A user of the old form can have run before the modification at one schedule and after it at another. The two windows of "The modification mode" close that hole.
- **A modification that the outputs do not show.** A reader of the source then reads code that does not run. The build record names each one, and the debugger points to the code that runs.
- **A printed copy of each generated or modified declaration.** A `Code` value already has a place in the source of the build program, which the reader has. Only a string has no place, so only a string gets a file.
- **A generated file only on an option.** A fault can occur in a build that ran without the option. The files hold the text of the strings only, so they are small.
- **Ambient file access at compile time.** The record of the compile does not name what was read, so a recipe of modus cannot reproduce it.
