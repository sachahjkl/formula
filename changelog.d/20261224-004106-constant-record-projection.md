type: Fixed

**Local copies of nested constant fields.** Local constants and variables can read fields of a `#run` result inside nested literals. Local names no longer hide the initializer's bindings. Strings, `cstring` values and byte slices keep their original addresses, even at length zero.
