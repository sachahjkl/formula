# String value parameters

Status: **Decided by the owner on 2026-12-10. Implemented on 2026-12-10.** `src/checker/poly.fm`, `program.fm`, `body_checking.fm`, `comptime.fm`, `expr.fm`; tests in `tests/string_value_parameters.fm`; first user `utf16.literal` ([utf16.md](utf16.md)).

## Purpose

A procedure takes a constant string as a polymorphic value parameter, `$text: string`, as it takes `$N: int`. The text is a constant in the body and in the signature: `len(text)` is a constant, a type is sized from it, and a `#run` in the signature reads it. The first user is `utf16.literal("kernel32.dll")`, a constant `[N]u16` whose length comes from its text, with one argument.

```formula
literal :: proc($text: string) -> [#run encode_count(text) + 1]u16 { ... }
KERNEL32 :: #run utf16.literal("kernel32.dll") // [13]u16, its NUL included
```

## What Odin does

- **A constant parameter of any type**: `proc($A: $B)`; `$S: string` is accepted, and each value is an instance of its own.
- **`len` of a constant string is a constant.**
- **No execution at compile time**, so no procedure of the text can size an array. For UTF-16, Odin has an intrinsic of the compiler, `intrinsics.constant_utf16_cstring :: proc($literal: string) -> [^]u16`, which `win32.L` names; its documentation says that native UTF-16 strings will replace it.
- formula takes the parameter of Odin, and a `#run` in the return type does what the intrinsic does, in the library.

## Decisions

- **The argument is a constant string**: a literal, a constant, a `#config`, a `#load`, a join or a slice of constants (`eval_const_string`). Another argument gives the error of a value parameter: "polymorphic value parameter requires a compile-time constant".
- **The type of the parameter is `string`**, or a distinct type whose base is `string`.
- **One table of the program deduplicates the strings by content** (`Program.poly_strings`, `poly_string_index` in `poly.fm`). An entry holds the text, its 64-bit FNV-1a hash and one constant string (`Ct_Value`) made with the entry. The instance key stores the string type and the full table index in separate columns. Equal texts share one instance across modules.
- **The table grows only outside the parallel check.** A worker of the parallel check finds the entry of its text, or stops the parallel pass for a sequential one (`parallel_abort`), as an instantiation does: a text with no entry has no instance yet.
- **The mangled name of an instance holds the hash, not the index**: `literal$s` and 16 hexadecimal digits. The index follows the order in which instances appear, and the output must not depend on the schedule. Two texts with the same 64-bit hash get the same name and two instances; the chance for 10,000 texts is about 3 in 10^12.
- **The name is a constant string in the body and in the signature**: a local constant whose value is the constant of the entry. It lowers as any string constant; `len(text)`, a slice at constant bounds, a join and a `#run` read it. A call of the instance from `#run` finds it in the cache by the same key; with no instance, the generic body runs with the binding.
- **Record parameters and expansions reuse the string key.** Publication restores the constant text for projections and members.

## Wide value parameters

A value key pairs its declared type with one word. For a 128-bit integer, enum or bit set,
that word indexes a dense array of word pairs. A lazy hash map compares both words on a hit.
A worker can read an existing pair. On a miss it requests sequential checking.
The program arena owns both collections. A failed insertion reports a storage error.

Keep ordinary values inline. Decode a wide key before evaluation or publication.
After a modification, intern the resulting pair before instance lookup.
A partial record retains its typed keys, including named arguments.
Names use the type and both hexadecimal words so allocation order cannot affect the output.
Ordinary baked procedure arguments already retain complete compile-time values.
An explicit bake of a polymorphic value parameter must produce a key that an ordinary call can use.
If the value has no key representation, report E6124 at the baked argument before publishing the specialization.
An array or record value can still bind an ordinary baked parameter.

## Refused

- **A key by an interned number of the compiler, or by the order of the instances.** Both depend on the schedule; the table key is the content.
- **A key by the hash alone.** Two texts with the same hash would share one instance: the code of one text for the other, with no error. The index of the table compares the content.
- **The text in the mangled name.** A text has any length and any bytes.
- **An intrinsic of the compiler for UTF-16, as in Odin.** `#run` computes it in the library; the language gets a general form.

## Tests

`tests/string_value_parameters.fm`, in debug, release and `#run`:

- The text in the body, `len(text)` as a constant (an array length, `#assert`), a `#run` in the return type, a join and a slice of constants as arguments, and a distinct string type.
- One instance for one text: two modules call the procedure with the same text, and its `@(static)` counter counts both calls; another text has another counter.
- The same program built on 1 thread and on 16 threads gives the same bytes and the same result.
- The errors: a runtime string for a procedure or record and a number for a string parameter.
- `tests/error_string_value_parameters.fm` holds the errors; `tests/stdlib_utf16.fm` uses `utf16.literal` with a literal, a constant and a join.

## String joins in argument inquiries

An inquiry can leave a runtime argument or an optional key unread. The join still
needs constant text for every operand. A checked string `#run` can supply text
later. A pending condition alone says nothing about the text it selects.
If the condition is known, only the selected branch supplies text. Otherwise,
an unread join needs proof for both possible branches. A required key can
settle the condition and check the selected branch on replay.
Inspection must neither run the condition nor publish a key request.

## Measures

Measured on 2026-12-10, `perf stat -e instructions:u`, `--threads 1`, the mean of three runs, release compilers:

- **On the same input** (the tree of `origin/master` 62d7934), the compiler before and after the change: a debug build of `src/driver` with `--cache never` takes 4,689.29 M and 4,689.17 M instructions (-0.003 %), `check` 1,698.82 M and 1,698.86 M (+0.002 %), and the two outputs are the same bytes: `src/driver` has no string parameter.
- **Each compiler on its own tree**: the build takes 4,689.29 M and 4,694.20 M (+0.105 %), `check` 1,698.82 M and 1,699.49 M (+0.039 %): the new tree holds the code of the change, about 120 lines that the compiler checks and compiles.
