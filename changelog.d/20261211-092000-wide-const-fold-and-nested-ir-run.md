type: Fixed

**128-bit typed integer constant folding and nested/128-bit `#run` calls on the IR.** Typed 128-bit constant expressions (`u128(1) << 80`, `i128` negation, shifts, division, and comparisons) now fold accurately on 128 bits instead of truncating to 64 bits; `#run` on the IR also runs 128-bit arguments and nested on-demand `#run` constant initializers.
