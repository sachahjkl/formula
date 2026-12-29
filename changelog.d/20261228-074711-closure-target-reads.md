type: Fixed

**Closure calls after a copy**: The checker now follows the callback and its environment at each read, including calls inside `#expand` and recursive calls. It reports E5051 when a returned callback retains a local capture and accepts a copy that a later assignment leaves safe.
