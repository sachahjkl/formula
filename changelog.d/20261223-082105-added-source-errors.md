type: Fixed

**Build programs keep diagnostics for added source.** If `code_add` queues invalid text, the final result reports the error and its location.
The compiler rejects invalid literals in generated declarations, fields, statements and expressions.
Lexical errors now point to the offending byte or the opening delimiter.
