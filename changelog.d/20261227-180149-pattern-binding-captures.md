type: Fixed

**Closure captures follow switch bindings.** A pattern binding or type switch keeps the captures of the field or variant it selects. A write through a reference binding updates the original value, even when the guard is false. A switch in a defer reads those captures when the defer runs.
