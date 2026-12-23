type: Fixed

**Procedure checks in workspaces.** An interrupted body check does not increase `message.checked`. If the caller waits, the compiler still reports each body error once, including errors in `#c_vararg` procedures.
