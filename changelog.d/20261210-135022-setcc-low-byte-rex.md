type: Fixed

**`std:arch/amd64` writes the registers it names**: `emit_setcc_low_byte` set `dh` for `sil` and `cl` for `r9b` (no REX prefix); the EVEX forms read `zmm14` for `zmm30` as a source in the register field `rm` (no bit X); and `emit_memory_register_operation` (`xchg`, `xadd`, `cmpxchg`) wrote `dh` for `sil` in its byte form and a wrong address for a base of `rsp`, `rbp`, `r12` or `r13`. Each now writes the register and the base it names; the compiler used none of these forms.
