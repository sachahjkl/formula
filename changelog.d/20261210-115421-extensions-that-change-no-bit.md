type: Changed

**Faster code for conversions and narrow integers**: in each mode, the code of x86-64 no longer extends a value whose bits already fit its type: a mask, a shift to the right, a field of a `bit_field`, a widening, or a sum that stays in its type. `benchmarks/bitfield_packet` runs 19% fewer instructions, `bitpack` 7% and `cfg_dfa` 7%, and the compiler, built by itself, compiles 1.3% fewer instructions in release (2026-12-10).
