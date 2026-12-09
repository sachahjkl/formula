type: Changed

**SIMD `std:strings` search and unrolled `std:hash.adler32`**: accelerated `index_byte` (5.0 GiB/s, 1.7x), `last_index_byte` (5.1 GiB/s, 2.3x), `index_string` (2.2 GiB/s, 3.0x), and `count` (4.6 GiB/s, 6.3x) using freestanding `#simd[16]u8` intrinsics, and unrolled `adler32` by 16 bytes inside the 5552-byte chunk (4.0 GiB/s, 1.7x).
