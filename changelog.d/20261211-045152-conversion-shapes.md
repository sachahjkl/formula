type: Fixed

**A conversion that the code cannot make is an error**: a conversion to a string, a slice, an array, a record or a union of a value of another shape, such as `([]u8)(text)` of a `cstring`, is an error that names the two types, where the compiler stopped with an internal error.
