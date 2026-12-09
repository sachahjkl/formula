type: Fixed

**`size_of`, `align_of` and `len` into a narrow field**: a store of one of them into a field narrower than 64 bits, such as `entry.align = align_of(T)` into a `u16`, wrote 8 bytes and overwrote the next fields and the frame. It now writes the field only.
