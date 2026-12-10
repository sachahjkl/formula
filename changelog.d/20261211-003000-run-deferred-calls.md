type: Fixed

**`#run` runs a `defer` that calls procedures with their own `defer`**: `defer total += wrap(inner())` in a loop, with a `defer` in `inner`, stopped `#run` with "`#run` cannot modify the variable `local`, which is not local" or "`local` is not declared", while native code ran it.
