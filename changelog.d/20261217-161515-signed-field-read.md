type: Fixed

**Signed bit fields**: In release builds, reading a signed field just after writing it now returns the stored value even when the compiler grows its operand storage.
