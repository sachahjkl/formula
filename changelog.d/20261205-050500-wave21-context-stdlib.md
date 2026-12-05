type: Added

**Wave 21 context fields and stdlib**: added `user_ptr: rawptr` and `user_index: int` to the built-in `Context` struct in both the self-hosted and bootstrap compilers, added `utf8.decode_last_rune_in_string`/`rune_size`/`rune_start`/`runes_to_string`/`string_to_runes`, `slice.simple_equal`, `strings.remove_all`, and `math` constants (`E`, `LN2`, `LN10`), optional-sign `is_inf`, `sign_bit`, `copy_sign`, `ldexp`, `ln`, `expm1`, `log1p`, `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, and `atanh` with concrete `f32`/`f64` overloads.
