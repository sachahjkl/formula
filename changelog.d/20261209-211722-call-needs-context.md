type: Changed

**A procedure with no context calls a procedure of the default form only with a context**: in a `"c"`, `"contextless"` or `"win64"` procedure, outside `push_context` and before `context = value`, such a call is now an error at the call, also when the callee reads no field of the context; before, the compiler accepted it, and a failed check in the callee read whatever the context register held. A call of an `#asm` procedure needs no context. `os.heap_allocator` and `lexer.token_text` are now `"contextless"`, so a procedure with no context can call them.
