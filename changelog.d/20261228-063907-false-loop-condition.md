type: Fixed

**Dead writes in loop conditions**: When a `for` condition always fails, A0002 keeps the writes from the condition and ignores the unreachable body and post statement.
