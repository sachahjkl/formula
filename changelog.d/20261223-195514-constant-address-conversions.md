type: Fixed

**Numeric constants from addresses.** Both conversion forms now give zero for `nil`, including in constant arrays.
If a number requires a procedure or storage address, the checker reports the conversion. Runtime conversions remain available.
