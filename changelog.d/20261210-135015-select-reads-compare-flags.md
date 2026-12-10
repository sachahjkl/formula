type: Changed

**Faster code for selects and comparisons in release**: a select tests its condition with `cmp` or `test` and moves with `cmov`, with no flag kept in a register and tested again, `(x & m) == 0` is one `test`, and a comparison with zero is `test r, r`; `rel_tree_walk` runs 15.9% fewer instructions, `bitfield_packet` 10.7% fewer, the 32 programs of `benchmarks/` 2.2% fewer (geometric mean), and the release code of the compiler is 0.93% smaller.
