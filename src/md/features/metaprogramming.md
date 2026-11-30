# Compile-time execution and the build program

## Purpose

A formula program runs formula code during its own compile: to compute a table, to generate code from a description, and to drive the build itself. The build program is a formula program: no second language describes a build. During the compile, the build program receives the messages of the compiler (a declaration was typechecked, a procedure was generated, a phase is complete), inspects them, and adds code. This is the form of Jai.

## Constraints

- **The output is a function of the inputs, byte for byte.** modus names each module by its hash, and its build is reproducible (property 11 of modus). Compile-time code is a part of the compiler: it must not read a clock, a path that the build did not declare, the environment, or the schedule of the threads.
- **The compiler is a stage of the bootstrap of modus.** Compile-time code runs in the compiler, on a Linux host and as a module of modus. So it runs in an interpreter of the compiler, not as code of the host.
- **No cost when unused.** A compile with no `#run` and no build messages does not start the interpreter and does not stop at the barriers of the phases.

## The three forms

### `#run`: execute any code

`#run expression` runs the expression at compile time and puts its value in the program as a constant.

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
- **The order.** A `#run` needs the typecheck of the procedures that it calls, and their IR. The compiler typechecks and lowers them first, on demand ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").

### `#insert`: generate code

`#insert` takes a compile-time string or a `Code` value and puts its declarations or statements at its place.

```
Fields :: [?]string{"x", "y", "z", "w"}

Vector4 :: struct {
	#insert #run fields_text(Fields, "f32") // "x: f32, y: f32, z: f32, w: f32,"
}

swap_all :: proc(a, b: ^Vector4) {
	#insert #run for_each_field(Fields, #code { a.$F, b.$F = b.$F, a.$F })
}
```

- **`#code { ... }`** gives a `Code` value: the parsed tree of the block, before the typecheck. A procedure takes it apart and builds a new one with the procedures of the package `compiler`.
- **A string** is parsed at its place, as if it was written there. A fault in it names the place of the `#insert` and the line of the generated text.
- **No macro of the text of the source.** `#insert` works on whole declarations, statements and fields, never on a part of a token.

### The build program and its messages

The build program is the `#run` of a procedure that creates a workspace, gives its options and inputs, and reads its messages.

```
package build

import "base:compiler"

#run build()

build :: proc() {
	w := compiler.workspace_create("kernel")
	options := compiler.options_default()
	options.output = .Modus_Module
	options.target_features = {.AVX2}
	compiler.options_set(w, options)
	compiler.collection_set(w, "modus", compiler.input_folder("src/library/modus"))
	compiler.intercept(w, {.Typechecked, .Phase, .Output})

	compiler.package_add(w, compiler.input_folder("src/kernel"))

	exports: Export_Table
	for message in compiler.messages(w) {
		switch m in message {
		case compiler.Typechecked:
			// One message holds a wave of declarations, in a stable order.
			for declaration in m.declarations {
				if declaration.kind == .Procedure && .Export in declaration.attributes {
					export_add(&exports, declaration) // the description, from the types
				}
			}
		case compiler.Phase:
			if m.phase == .Typechecked_All && !exports.written {
				// New code: parsed and typechecked in the next wave.
				compiler.text_add(w, exports_source(&exports))
				exports.written = true
			}
		case compiler.Output:
			// The machine code, the symbols and the line rows of the module.
			// The writer of modus makes the file: one writer of the format.
			module_file_write(m, &exports, compiler.output_place(w, "kernel.module"))
		}
	}
}
```

## The messages

| Message | When | What the build program reads |
|---|---|---|
| `File` | A file of an input is read | Its name, its hash, its count of lines |
| `Typechecked` | A wave of declarations has its types | Each declaration: its name, its package, its kind, its type, its attributes and notes, its `Code` tree with the types |
| `Generated` | A wave of procedures has its machine code | Each procedure: its size, its count of instructions, its stack frame. Read only |
| `Phase` | A phase ends for the whole workspace | `Parsed_All`, `Typechecked_All`, `Generated_All`, `Written` |
| `Output` | The code of the workspace is placed | The segments with their bytes, the symbols, the relocations, the line rows, the types and the variables for the debug information |
| `Error` | A diagnostic | Its place and its text. The build program can count it, not hide it |
| `Complete` | The end | The counts and the time of each phase, for the measures |

- **What the build program can add.** Text or `Code` with `text_add` and `code_add`, before the phase `Generated_All`. A new package or file with `package_add`.
- **What it cannot do.** Change or remove a declaration that exists, or change the body of a procedure. Reason: a typechecked declaration has users that were checked against it; a change after that point makes those checks false, and the compiler must not track them again.
- **The filter.** `intercept` names the kinds of messages. A kind that is not named costs nothing: the compiler does not build the message and does not wait.

## The phases and the waves

The compiler works in parallel, so the order in which declarations finish their typecheck changes from one compile to the next. The messages must not show that order. So the compiler delivers them in waves:

1. **A wave** is the set of units that finished a step since the last delivery. At the barrier, the compiler sorts the wave by a stable key: the index of the package in the order of the inputs, the path of the file in the package, and the offset of the declaration in the file. Generated text has the key of the message that added it, then the order of the additions.
2. **The build program reads the whole wave**, in that order, while the compiler waits. Code that it adds goes to the next wave.
3. **`Typechecked_All`** comes when no unit is left. If the build program adds code during it, the compiler typechecks that code and sends `Typechecked_All` again. A workspace that adds code at each of 16 rounds of `Typechecked_All` stops with an error: the bound is an option.
4. **The layout of `Context` is closed** at the first `Typechecked_All` ([context.md](context.md), "Refused forms").

The cost of a barrier is the wait of the threads for the slowest unit of the wave. The compiler makes a wave at the end of each phase, and inside a phase only when the build program intercepts the messages of that step.

## Determinism

What compile-time code can read:

- **The files of the inputs.** The build program names each input with `input_file` or `input_folder`. The compiler records the path and the BLAKE3 hash of each file it reads. A recipe of modus gives the inputs by hash, so the record of the compile names exactly what it read. `#load("name")` reads a declared input only.
- **The options, the source and the messages.**
- **Its own memory.** Each run has an arena of the interpreter. A pointer of compile-time code is an offset in that memory: it never shows an address of the host.

What it cannot read: a clock, the environment, a path of the host that is not an input, the network, a random source (a seed in the options gives a generator of the base package), the count of threads, the order of the work.

What it can write: only the outputs that `output_place` names, in the folder of the outputs, and the messages of the log. A recipe of modus takes the outputs as a tree.

The test that breaks the design on its first day: compile the same workspace with 1 thread, with 16 threads, and with 16 threads and the option `--schedule-seed=N`, which shuffles the order of the work queue with a seed. The outputs and the log of the build program must be the same bytes for each N.

## The interpreter

- **It runs the SSA IR of the compiler** ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "The IR"), after the same front end and the same lowering as the machine code. So a procedure has one meaning: there is no second front end for compile-time code.
- **Its memory model is the target:** x86-64, 64-bit addresses, little-endian, the layout of the types of the target. Its float operations are the operations of SSE, on the host processor, which gives the same bits.
- **Each access is checked** against the arena of the run. A fault stops the compile with the stack of the compile-time procedures and their places in the source.
- **`mem_copy`, `mem_set` and `mem_compare`** run as native code of the compiler: the main cost of a writer of files is a copy of bytes.
- **Budget.** A run has a bound of instructions (an option). An endless loop stops the compile with its place.

## Refused forms

- **Native execution of compile-time code** (generate x86-64 for it and call it in the process of the compiler). It runs faster, but it gives compile-time code the addresses of the host and the whole memory of the compiler, and it needs executable memory, which a module of modus does not get by default. It is a possible later step if a measure shows that the interpreter takes more than 10% of a build of modus (`ROADMAP.md`, "Maybe").
- **A second language for the build** (a script language, a file of rules, a `Makefile`). The build program is formula, with the types and the tools of the language.
- **Messages in the order of completion.** They give a different log and different generated code at each compile.
- **A change of an existing declaration by the build program.** Section "The messages".
- **Ambient file access at compile time.** The record of the compile does not name what was read, so a recipe of modus cannot reproduce it.
