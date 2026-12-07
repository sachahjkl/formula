type: Added

**`#no_alias`, multi-slice zip loops, `@(cold)`/`#unlikely`/`#likely`, and `#threaded switch`**: Formula now supports `#no_alias` slice/pointer parameters (with debug overlap trapping and static non-aliasing for SSA alias analysis and overlap-free AVX2 vectorization), multi-slice zip loops (`for &dst, a, b in out, xs, ys`), `@(cold)` procedures and `#unlikely`/`#likely` branch hints (sinking cold blocks and weighting register allocation), and `#threaded switch` with `continue switch(next_expr)` emitting per-arm indirect jump dispatch.
