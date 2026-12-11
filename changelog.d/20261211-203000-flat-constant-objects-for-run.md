type: Added

**Represented `#run` and constant aggregate results as flat constant objects (`Program.constant_objects`).** Compile-time `#run` code can now return arbitrary pointers into compile-time memory (including cyclic pointer graphs, shared DAG pointers, interior pointers, `any` values, and `cstring` values) and arbitrarily deep structures with no nesting limit; removed `COMPTIME_VALUE_NEST_LIMIT`, the 640 MiB `comptime_eval_pool` reservation, and recursive value-tree walks across the checker, reachability, lowering, x86-64, and WASM backends.
