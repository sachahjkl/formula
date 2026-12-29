type: Fixed

**Saturation on 128-bit integers.** Saturation preserves all 128 bits in constants, compiled code and `#run`. The checked operators `+?`, `-?` and `*?` reject a 128-bit operand on either side.
