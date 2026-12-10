type: Changed

**Faster code for loops in release**: a loop whose test stands at its top now runs the test again at its jump back, so each turn ends with one conditional jump instead of a jump to the test; the 32 programs of `benchmarks/` run 2.7% fewer instructions (geometric mean), `sort` 7.5% and `fannkuch` 7.2% fewer.
