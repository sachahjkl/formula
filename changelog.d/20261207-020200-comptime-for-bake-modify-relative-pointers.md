type: Added

**Compile-time `#for` over `#fields(T)` / `#variants(E)` with `@(...)` note queries, `#bake_arguments`, `#modify`, and `#rel` relative pointers**: Formula now supports zero-RTTI compile-time `#for` unrolling over struct/bit_field fields and enum/union variants with `f.has_note(N)`, `f.note(N)`, and typed `v.(f)` lvalue field access, `#bake_arguments` partial specialization, `#modify` polymorphic type rewriting and rejection, and `#rel(i16)`/`#rel(i32)` relative pointers and slices across debug, `--release`, `--cpu=x86-64-v3`, and `#run`.
