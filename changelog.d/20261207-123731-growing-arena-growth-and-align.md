type: Fixed

**`Growing_Arena` geometric chunk growth and pointer-width alignment**: `Growing_Arena` now doubles chunk sizes up to `1 MiB` (`MAX_GROWING_ARENA_GEOMETRIC_CHUNK_SIZE`) and computes pointer alignment and tail-resize checks with overflow-safe `uintptr` arithmetic.
