type: Fixed

**An untyped integer constant is exact up to 128 bits**: the checker folded untyped integer constants on 64 signed bits, so `0xFFFFFFFFFFFFFFFF > 0` was false, `0xFFFFFFFFFFFFFFFF / 3` was 0, `-16 >> 2` shifted in zeros, and `wide: u128 = BIG` with `BIG :: 0xFFFFFFFFFFFFFFFF` gave 2^128 - 1; `#run` gave the exact values.
