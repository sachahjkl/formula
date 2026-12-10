type: Fixed

**`type_of` of a field of a local**: in a procedure, `type_of(r.status)` of a local record `r` gave `int` instead of the type of the field. So `x: type_of(r.status) = 70000` compiled for a `u16` field, and `size_of(type_of(r.status))` gave 8 instead of 2. It now gives the type that the check of the expression gives.
