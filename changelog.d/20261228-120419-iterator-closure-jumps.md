type: Fixed

**Closure escapes through iterator jumps.** The checker now reports E5051 when a `break` or `continue` in an inserted iterator body lets a returned closure capture a local variable.
