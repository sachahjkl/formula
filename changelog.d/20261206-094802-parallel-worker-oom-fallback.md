type: Fixed

**Parallel loader and codegen sub-arena fallback**: Parallel file-loading and codegen workers now always roll back and fall back cleanly to the main arena when a large file or procedure exceeds a worker's remaining sub-arena capacity, fixing spurious `lexical error` and empty parse errors under `--threads`.
