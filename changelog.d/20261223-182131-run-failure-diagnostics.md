type: Fixed

**Compile-time execution errors**: Each failed `#run` reports its own error even after an unrelated failure. If a procedure body fails its check, callers keep the original diagnostic. The compiler no longer emits `E7066` at each call.
