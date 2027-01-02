# Data-oriented language constructs

## Purpose

Formula targets high-throughput systems code (`src/`, Modus, Trame, `designer`, and native desktop tools). Everyday data-oriented code still suffers from three recurring sources of friction: manual bit-masking and layout boilerplate, conservative optimizer assumptions across slices and dispatch loops, and repetitive per-field reflection/serialization/UI code.

This file records the intent of the next four waves of language constructs in the Jai lineage, ordered by dependency and impact. Every construct must have zero runtime overhead when unused, preserve byte-for-byte build determinism across thread counts, and keep `bootstrap/seed` bootstrapping `src/` cleanly.

## Wave A: Layout and scope ergonomics (implemented)

### 1. Typed `bit_field` backing integers

```formula
Node_Sym :: bit_field u32 {
	index: u32          | 28,
	tag:   Node_Sym_Tag | 4,
}
```

- **Semantics:** Backed by a single integer type (`u8`, `u16`, `u32`, `u64`, `u128`, or explicit-endian `u16le`..`u64be`). Fields pack LSB-first in declaration order; total width must not exceed the backing integer's bit width.
- **Constant reads:** A packed value can live in two words, including inside a constant record. Project the member from both words before converting it to its declared type. Extend the sign from the last packed bit. A file variable initialized from a member takes its declared type, as for a record member.
- **Assignment:** A right-hand value must be assignable to the declared field type, including a result of a call. In a multiple assignment, the compiler stages the right-hand values before it writes any target. Each field write reads the current backing word so it preserves other fields, including fields written by earlier targets.
- **Logical assignment:** Evaluate the target once. Read its boolean before deciding whether to evaluate the right operand. If the boolean decides the result, skip the write too. Otherwise, read the backing integer again after the operand runs so the write preserves changes to neighbouring fields.
- **Other compound assignments:** Evaluate the target address once, then the right operand, then read the backing integer. The operand can change both the member and its neighbours. Compute in the declared member type, even for a four-bit slice of an `i128`. Truncate only when inserting the result into the same backing bits.
- **Lowering:** Field reads and writes lower directly to shifts and masks in SSA IR, with zero runtime overhead and full SROA support.
- **Why:** Replaces raw bit-mask magic constants in `src/checker/` (`node_symbols`), `src/ir/` (`Ir_Function.flags`), `src/codegen/encoder.fm` (ModR/M, REX, VEX), binary format headers (`pe.fm`, `elf_obj.fm`, `modus.fm`), and Modus hardware registers.

### 2. `#place` overlaid struct views

```formula
Vector4 :: struct {
	x, y, z, w: f32,
	#place x; xy:  Vector2,
	#place x; xyz: Vector3,
	#place x; r, g, b, a: f32,
	#place x; e: [4]f32,
}
```

- **Semantics:** Places the following field declaration(s) at the byte offset of the named sibling field. The struct's total size and alignment are the maximum across all primary and placed fields.
- **Why:** Eliminates nested anonymous `#raw_union` boilerplate in math types, binary headers, and hardware descriptors while preserving flat field access (`v.xy`, `v.rgb`, `v.e[i]`).

### 3. Caller-scoped `defer` inside `#expand`

- **Semantics:** A top-level `defer` in an `#expand` body runs when the caller leaves its enclosing block. Inner blocks keep their own deferred actions. Run registered actions in reverse order alongside the caller's actions.
- **Registration follows evaluation.** A skipped operand or unselected branch registers nothing. An early return before a registration also skips it. Each loop iteration starts with no registrations from the previous iteration. Never read an expansion's arguments on a path that skipped the call.
- **Why:** Turns repetitive guard pairs (`mark := memory.arena_mark(s); defer memory.arena_reset(s, mark)`, mutex scopes, profiler zones, `push_context` helpers) into one-line library calls with zero new keywords.

## Wave B: Data-oriented runtime performance (implemented)

### 4. `#no_alias` on slice and pointer parameters

```formula
axpy :: proc(dst: #no_alias []f64, src: #no_alias []f64, s: f64)
```

- **Semantics:** Promises that memory accessed through a `#no_alias` parameter does not overlap memory accessed through any other pointer or slice parameter for the duration of the call.
- **Scope:** A global or a pointer loaded from shared storage can refer to the same bytes as the parameter. The caller can supply that address before the procedure starts. Escape analysis inside the procedure cannot rule this out.
- **Debug verification:** The compiler checks ordinary slice ranges on entry if either parameter has `#no_alias`. It does not check pointer parameters.
- **Release codegen:** Feeds directly into `opt_alias_analyze` (`src/ir/opt_alias_loads.fm`) and `loops_vectorize` (`src/ir/vectorize.fm`), unlocking LICM, load forwarding, FMA accumulation, and overlap-check-free SSE2/AVX2 vector loops.

### 5. Multi-slice zip loops

```formula
for &dst, a, b in out, xs, ys {
	dst = a * s + b
}
```

- **Semantics:** Iterates multiple slices (or fixed arrays) in lockstep over `0 ..< min(len(s0), len(s1), ...)`, optionally with `&` for mutable element references and a trailing index variable.
- **Overlapping inputs:** An ordinary sequential zip loop reads each row when it reaches that index. A write can change a later input. Both named and implicit loops preserve this dependency. The optimizer needs proof of independence before processing rows together.
- **Lowering:** Computes the shared trip count once before the loop, proving every element access in bounds without `#no_bounds_check` and exposing a single canonical induction variable to `vectorize.fm`.

### 6. `@(cold)` procedures and `#unlikely` / `#likely` branch hints

- **Semantics:** `@(cold)` marks error handlers, panic helpers, and slow growth paths (`program_error`, `arena_grow`); `#unlikely(cond)` and `#likely(cond)` annotate branch conditions.
- **Lowering:** Propagates block-temperature weights into `x64_ra.fm` and `ssa_emit.fm` so cold blocks sink after the procedure epilogue and hot-path registers do not spill to satisfy cold-only calls.

### 7. `#threaded switch` and `continue switch(next_expr)`

```formula
#threaded switch op {
case .Add:
	// ...
	continue switch(code[pc])
case .Halt:
	return acc
}
```

- **Semantics:** Structured threaded dispatch over dense integer or enum values. Each `continue switch(expr)` emits a direct indirect jump through the jump table at the end of its case arm rather than branching back to one shared loop header.
- **Why:** Matches C's GNU computed-goto performance on bytecode VMs (`benchmarks/interp`, `benchmarks/expr_vm`, `src/checker/comptime.fm`) and DFA lexers without unsafe label pointers.

The checker needs only the nearest threaded switch. Restore the enclosing subject when leaving a nested switch.
An inserted iterator body uses the caller's threaded switch, not an internal switch of the expansion.
A separate execution of `#run` has no enclosing switch. The statement nesting limit also bounds threaded switches.

## Wave C: Compile-time power and zero-copy data (implemented)

### 8. Compile-time `#for` over `type_info(T).fields` and `type_info(E).variants` with `@(...)` note queries

The checker keeps the active bindings in nesting order. A copied checker borrows the outer prefix and owns its additions.
Restore the outer count when the iteration ends. The statement nesting limit already bounds the chain.
An independent limit on active bindings rejects valid reflection over nested records.

Builds directly on typed compile-time notes ([notes.md](notes.md)).

```formula
inspect_struct :: proc(ctx: ^ui.Context, v: ^$T) -> (changed: bool) {
	#for f in type_info(T).fields {
		#if !f.has_note(ui.Hidden) {
			#if f.type == f32 && f.has_note(ui.Slider) {
				s :: f.note(ui.Slider)
				changed |= ui.slider_f32(ctx, s.label, &v.(f), s.min, s.max)
			} else #if f.type == bool {
				changed |= ui.checkbox(ctx, f.name, &v.(f))
			}
		}
	}
	return changed
}
```

- **Compile-time field descriptors (`type_info(T).fields`):** Each iteration binds a compile-time field descriptor `f` with `f.name` (`string`), `f.type` (`typeid`), `f.offset` (`int`), `f.has_note(Note_Type)` (`bool`), and `f.note(Note_Type)` (`Note_Type`), plus typed lvalue access `v.(f)` (and `&v.(f)`).
- **Compile-time variant descriptors (`type_info(E).variants`):** Analogous compile-time unrolling over enum members (`v.name`, `v.value`, `v.has_note`, `v.note`) and tagged-union variants.
- **Collection diagnostics:** Resolve `type_info` by its binding. The builtin supports reflection without `#run`. A local procedure that shadows it follows the same constant rule as a module procedure. An ordinary call gives E7018 with advice to write `#run` before the call. A variable read gives E7062. Use E5074 when the collection is not constant and the checker has no more specific diagnostic, as for a pointer dereference.
- **Lowering:** Unrolls completely during body checking and monomorphization before IR lowering. Dead `#if` branches are discarded; the backend emits straight-line direct field accesses with zero RTTI tables, zero `any` boxing, and zero runtime loops.
- **Primary consumers:**
  - **Trame `designer` & `gui_toolkit`:** One generic inspector panel, preset serializer, and undo-diff engine driven by `@(ui.Slider{...})`, `@(ui.Color_Picker)`, `@(ui.Section{...})`, and `@(ui.Hidden)` notes on widget and document structs.
  - **`tools/` (`formulatool`, CLI parsers, binary/JSON codecs):** Declarative flag structs (`@(cli.Flag{...})`), zero-overhead JSON/binary codecs, and SoA table compaction helpers.

### 9. `#bake_arguments` (partial specialization)

- **Semantics:** `specialized :: #bake_arguments(generic_proc, flag = true, cmp = less_u64)` produces a specialized procedure with selected constant or procedure parameters folded into the body.
- A named procedure can stay a direct binding for a procedure parameter. For `any` or a union, store the converted value.
  Use the concrete procedure type and the same constant conversion as for a value returned by `#run`.
  A typed null procedure keeps its payload type or union variant.
- **Why:** Eliminates inner-loop mode branches and indirect callback calls in sorting, rendering, hashing, and codegen emitters without copy-pasting specialized functions.

### 10. `#modify` clauses on polymorphic procedures

- **Semantics:** Runs a compile-time block at polymorphic instantiation time that inspects or rewrites bound `$T` parameters before typechecking the body (for example, collapsing same-sized integer types or normalizing `[N]T` to `[]T`).
- **Two evaluation times:** A nested `#run` runs while the checker prepares the block. It sees the incoming specialization constants, subject to lexical shadowing. Ordinary expressions read writable slots when the interpreter runs the block. Only those reads can observe earlier assignments. A result type without an input binding and ordinary variables have no value for the nested run.
- A dynamic `$$` argument has no name in the block. A constant `$$` argument supplies an input like `$`. A runtime parameter of an expansion remains a variable.
- **Why:** Reduces monomorphization bloat and compile time while keeping call sites concise.
- **A call of the procedure in its own block is a cycle**: the block runs before the instance exists, so the call needs the block again before it ends. It is an error at the call, `` the `#modify` block of `only_ints` calls `only_ints`, whose block is not done `` (`SYMBOL_MARK_MODIFY_RUNNING`), as a `#run` that calls the procedure of its body is. Until 2026-12-11 the check ran the block again until the stack of the compiler ended (`formulatool fuzz`, seed 480001533; `tests/error_modify_cycle.fm`).
- **An active block counts as one instantiation level.** A block can request another template before the checker knows the final instance key.
  Check reentry first (E6115). If a decision needs evaluation, use the existing depth limit (E6106).
  Release the level before checking the resulting instance. Reusing a completed decision needs no level.
  Borrow a checker from the same pool as a signature probe. Its inline scopes otherwise consume most of the stack
  when each block also checks a `#bake_constants` expression.

### 11. Relative pointers and relative slices (`#rel(i32) ^T`, `#rel(i32) []T`)

- **Semantics:** Stores a signed `i16` or `i32` byte offset relative to the pointer's own storage address (`0` denotes `nil`). Dereferencing computes `rawptr(uintptr(&p) + uintptr(isize(p.offset)))`. Relative slices pair a relative base offset with a `u32`/`u16` length.
- **Why:** Cuts pointer memory footprint in half for ASTs, BVHs, and UI trees, and enables zero-copy `mmap` loading of assets, caches, and Modus IPC buffers with zero pointer relocation.

The offset belongs to its storage address. To copy an individual relative value, resolve the source offset before computing the offset at the destination. A byte copy of a complete relocatable region preserves offsets within that region.

Passing a record by value can move its bytes, even if the IR forwards a read-only parameter.
The native ABI can move the argument through registers or another stack slot. The interpreter can reuse its storage.
Only links that move with their targets retain their meaning in the copy. A link outside the record needs a stable base.
Pass the record by address in that case. Do not promise the same address for a by-value parameter.
Rebasing every field to preserve the original target breaks links within a copied record and requires an active member for each raw union.

An indirect result can construct an offset to a live object outside the result. Keep its final address through calls and closure adapters.
Copying the bytes changes the target. Re-encoding after the call can be too late: the target can be out of range from a temporary.
Record relative storage during layout, including nested fields and result tuples. Follow only values stored in the result.
Neither a pointer to a record nor a slice of records carries the relative fields of its elements.

A zero-length view can still point into live storage. Preserve that address when encoding the offset because `raw_data` exposes it. Only a null address maps to the nil offset. Slice equality with `nil` still tests the length.

Module and local aliases use the parser's range of type nodes. An alias of a relative pointer or slice keeps its offset width.

Lower a relative pointer expression to an absolute address. Decode an offset only when the expression reads storage. Constants, conversions, calls and conditional expressions can supply the address directly. Lower a relative slice into its destination. Each selected branch writes that destination, and materialized values use the same compact layout as variables.

A scalar call passes and returns the resolved address of a relative pointer. A call passes a relative slice through storage and writes a relative slice result at its destination. Moving the compact bytes through registers loses the base address.

When a call expands a tuple of results into arguments, it decodes each relative pointer from its field in the result buffer. A tuple assignment also reads each field in its source layout. If a slice changes layout, write the decoded address and length in the destination layout. An explicit conversion to a named relative slice uses the same layout as an implicit conversion.

A typed `nil` has no target address. Its stored offset is zero, and its stored length is also zero for a slice. Constants and compile-time results use the same representation. A non-nil relative value cannot leave `#run` as a standalone constant because its offset depends on storage in the run.

## Wave D: Next-generation layout and structured parallelism (implemented)

### 12. Typed-index slices (`[Distinct_Id][]T`)

- **Semantics:** Extends `[Enum]T` key enforcement to dynamic slices keyed by a `distinct` integer handle (`types: [Type_Id][]Type_Info`). Indexing requires the exact key type; `for id, &elem in table` binds `id` with the key type. Representation stays identical to `[]T`.

### 13. Target-width `#simd[auto]T` and `#soa` vector loops

- **Semantics:** Selects the active `--cpu` register width (128-bit SSE2 on `baseline`, 256-bit AVX2 on `x86-64-v3`, 512-bit when AVX-512 lands) and lowers `for #simd` over slices and `#soa` tables with an automatic scalar tail.

### 14. `#aosoa[N]T` and `@(hot)` / `@(cold)` field groups

- **Semantics:** Packs hot fields into `N`-lane cache-line-aligned AoSoA tiles while routing `@(cold)` fields (`name`, `doc`, `debug_loc`) into a separate cold slab, preserving a single logical struct definition.

### 15. Calls and writes in `for #parallel`

The checker requires `#pure` calls in the loop. It checks each named write target against each enclosing parallel loop.
The destination of the builtin `copy` is a write target. Its source is a read.
The backend currently emits a serial loop. The checks apply before lowering, independently of the execution strategy.

Each iteration owns the storage of its local variables.
A loop reference selects a separate element of the iterable evaluated at the loop header. This proves separation for the binding's own loop only.
Follow the iterable even for the binding's own loop, so the reference cannot hide a global, a static or an unproven indirection.
For an inner loop reference, the iterable itself must supply separation against each outer parallel loop.
The local slot of a pointer or slice is separate from the storage that it names.
A field or fixed array element keeps the separation of its storage. Following a stored pointer or slice can lose that separation.

An assignment to an outer array or slice must select a separate element for each enclosing parallel loop.
The proof uses each loop's resolved index. Assignment to that index or exposure of its address invalidates the proof.
The checker verifies this condition after it checks the body, including nested loop conditions and post statements.
A serial loop can return to an earlier write after it changes the index.
A probe checks its own writes without adding obligations to the enclosing body.

A slice expression over a separate fixed array keeps that array's separation.
An explicit index into a slice expression needs a zero start to prove separation by itself.
A reference to an element uses the loop's captured iterable, so a slice offset at that header does not invalidate the binding's own separation.
Reject indirection when the checker cannot prove separation. Reject targets rooted at a global or static binding.
Inserted expressions keep the bindings of their checked source.

`#no_alias` separates parameters. It says nothing about two indices into one parameter.
The proof follows the checked target expression and loop bindings. It does not trace a local slice descriptor back through its assignments.
The checker does not compare distinct target paths or compare reads with writes.
The caller must avoid overlap between iterations, including overlap through aliasing or calls.

## Refused forms

- **Text-macro or preprocessor metaprogramming:** `#for type_info(T).fields` and `#bake_arguments` operate on typed AST/type tables, never unparsed token streams.
- **Mandatory runtime RTTI for generic inspection:** `#for type_info(T).fields` generates static monomorphized code with zero `.rodata` reflection tables unless a runtime `type_info` lookup is reachable.
