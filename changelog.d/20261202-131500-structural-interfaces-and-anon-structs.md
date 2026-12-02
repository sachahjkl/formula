type: Added

**Structural interfaces and unnamed struct identity**: polymorphic parameters now accept `$T/interface S` (and `$T: typeid/interface S`), including compound shapes and polymorphic `struct` templates such as `Slice_Like($E)`, with call-site field diagnostics and procedure-group dispatch; unnamed `struct { ... }` types with identical fields, order, and record flags now share one canonical type identity while named `struct` declarations remain nominal.
