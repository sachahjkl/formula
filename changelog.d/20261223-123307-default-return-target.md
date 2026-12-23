type: Fixed

**Early returns from omitted arguments.** The compiler checks `or_return` in defaults against the caller's results, including calls through a procedure value. It rejects propagation inside `defer` or outside a procedure, and rejects direct `return` in a default.
