type: Fixed

**The seed compiler writes the strings of a constant array**: `fm2` writes each string, `cstring`, nested array and record of a constant array or record into the program that it builds, where it wrote zeros before, so a constant array of strings read as empty strings with no error. It refuses, with an error at its place, an element that it does not write: a f32, an integer as a f64, a slice, a procedure or a pointer that is not `nil`, and an array or a record from a call.
