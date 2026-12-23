type: Fixed

**Typed projections in `#run`**: Compile-time code can read independent fields of any supported value size, with their declared types. Reads of other aggregates keep initializer order. A run that returns no value reports an error instead of failing during code generation.
