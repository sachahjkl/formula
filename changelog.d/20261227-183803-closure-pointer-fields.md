type: Fixed

**Returning closures through record pointers.** The compiler now rejects a return through `pointer.field` when the field can hold a closure that captures local variables.
