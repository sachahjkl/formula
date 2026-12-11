type: Fixed

**A polymorphic interface checks its where clause**: `$T/interface Num_Box($E)` refuses a record whose field binds `E` to a type that fails `where intrinsics.type_is_numeric(E)`, where the match read only the fields and the call passed.
