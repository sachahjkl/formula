type: Fixed

**`&` takes the address of a value with no place**: `&0x3F`, `&count()` and `&LIMIT` passed the check, then stopped the build with an internal error, and `#run` refused them; now each points to a copy of the value in a local of its concrete type, in native code and in `#run`.
