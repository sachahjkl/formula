type: Fixed

**Typed `nil` values.** Constants now use the same zero value as assignments and returns, including for records and 128-bit enumerations.
Formula rejects `nil` for unions declared with `#no_nil`.
Comparisons with `nil` evaluate the other operand once in either order. Empty `#soa` slices now compare equal to `nil`.
