type: Changed

**Faster code for the writes of the fields of a `bit_field` in release**: the writes of several fields of one word share one mask, where each write cleared its bits with its own mask, and a read of a field between two writes reads the word from before them. `bitfield_packet` runs 115 instructions for each packet instead of 121 (4.9% fewer instructions, 9.2% fewer cycles).
