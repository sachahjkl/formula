type: Fixed

**Nested `using` field offset**: selector expressions that reach a field through `using` at a non-zero offset now preserve the enclosing offset instead of clearing it to zero during typechecking.
