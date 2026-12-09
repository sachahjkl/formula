type: Fixed

**`*|` on `u32` saturates when the exact product passes 2^63**: `max(u32) *| max(u32)` gave 0 instead of `max(u32)`, because the product was compared as a signed value.
