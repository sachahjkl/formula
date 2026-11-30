# The translator from the Odin of modus

## Purpose

The translator converts the Odin of modus to formula by rule, so that about 1.09 million lines are converted and not rewritten. It runs at each check of modus until the switch, because modus keeps changing in Odin until then.

## Constraints

- **Mechanical.** Each construct of the subset of modus has one rule. A construct with no rule is refused, with its file, line and column. The translator never guesses.
- **Readable output.** The output is the source that modus keeps after the switch: the same names, the same comments at the same places, the same order of declarations.
- **The source of truth stays Odin until the switch.** The translated tree is an output of the check, never edited by hand.

## The chosen form

- **An Odin program** in `tools/translate` of this repository, built with the Odin compiler of modus. It reads each file with `core:odin/parser` of the same release of Odin, and prints formula from the tree. Reason: the parser of the source language is the parser of its compiler; a second parser of Odin in C is code to keep that disappears at the switch.
- **It keeps the comments** by their offsets in the tree.
- **It writes a report**: for each construct, the count of uses, and for each refusal, its place. The report is a measure of each layer ([../../../ROADMAP.md](../../../ROADMAP.md)).

## The rules

Most constructs are the same text, because the syntax of formula is the syntax of Odin:

| Odin | formula |
|---|---|
| Declarations, procedures, records, enumerations, unions, `distinct`, `bit_set`, arrays, slices, `#simd`, `where`, `$T` | The same text |
| `intrinsics.` procedures that modus uses | The same names in `base:intrinsics` of formula |
| `proc "contextless"` and `proc "c"` | The same |
| A default `proc` that reads no context | The same: it pays nothing ([../features/context.md](../features/context.md)) |
| `#load(path)` | `#load(name)` of an input that the build program of modus declares |
| `ODIN_OS`, `ODIN_ARCH`, `ODIN_DEBUG` and other constants of the compiler | Constants of the options of formula, by a table |
| `#config(NAME, default)` | The same; the build program gives the value |
| `[dynamic]T`, `map[K]V` (where used) | `Array(T)`, `Map(K, V)` of `base:`, with the allocator made explicit at each call |
| `when` | The same |

## What does not translate mechanically

Each item is counted by the report before the work starts. The plan does each by hand once, in the Odin source of modus, so that the translator stays a printer:

- **A read of the Odin `context`** (`context.allocator`, `context.logger`, `context.user_ptr`). modus forbids it in `src`; any that remains is a fault of modus to fix in Odin first.
- **`any`, `typeid` at run time, `type_info_of`, `fmt`-style printing.** formula has no run-time type information. A use becomes a table that `#run` builds, or a direct call.
- **`core:` imports.** Only the copy of the cryptography of Odin uses them: it becomes a package of modus with its own imports.
- **`foreign` blocks and the assembly files** (`src/runtime/memory.asm`). They stay assembly of modus, which a module imports, or become procedures with intrinsics.
- **Intrinsics of Odin with no formula form.** Each one is added to formula, or the use is changed in Odin.
- **Behaviour that differs.** A program that depends on a detail that formula changes (the order of evaluation of a call's arguments, a result of a float expression contracted by LLVM) is found by the tests, not by the translator.

## The checks

- **Layouts.** For each type of modus, the size, the alignment and the offset of each field under formula equal those under Odin. The tool of modus already writes these numbers for its byte layouts; the check compares them.
- **Round trip of the syntax.** Each translated file parses with formula, and the count of declarations equals the count in Odin.
- **Behaviour.** The host tests of each translated package pass under formula; then the machine tests of the image built by formula.

## Refused forms

- **A translation by hand.** 1.09 million lines.
- **A translator in C inside the compiler** (formula reads Odin). Two front ends in the compiler, and the compiler keeps a second language after the switch.
- **A formula that reads Odin unchanged.** Then formula is Odin with another compiler, and it cannot add the context, `#run` and the build messages where they conflict with Odin.
