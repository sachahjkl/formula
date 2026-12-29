type: Fixed

**Closure captures across loop iterations.** The checker reports an escaping closure at the return that reads it, including after a jump or a copy of a record field. A checked integer conversion in a range bound preserves its width and sign when the checker decides which returns are reachable.
