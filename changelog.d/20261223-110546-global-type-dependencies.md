type: Fixed

**Global type dependencies.** An early `#run` now sees the types of globals in compound expressions. Long chains of `type_of` queries and array literals no longer consume the limit on nested types. The compiler reports cycles and retries missing declarations after `code_add`.
