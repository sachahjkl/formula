type: Changed

**Reuse checked signatures for more calls.** Perf can reuse generic signatures with inferred defaults. The checker still infers each default in the current program. Fixed positional expansions use the current signature to bind arguments.
