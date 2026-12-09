type: Changed

**64-bit SWAR `std:strings` search and unrolled `std:hash.adler32`**: accelerated `index_byte`, `last_index_byte`, `index_string`, and `count` using freestanding 64-bit SWAR word scanning (zero-C `fm2` bootstrap safe and 0-SIMD kernel safe), and unrolled `adler32` by 16 bytes inside the 5552-byte chunk (4.0 GiB/s, 1.7x).
