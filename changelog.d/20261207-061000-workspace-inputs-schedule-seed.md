type: Added

**Workspace declared inputs by BLAKE3 hash, `#load` cache tracking, and `--schedule-seed`.** Added `compiler.input_file`, `compiler.input_folder`, `compiler.input_count`, `compiler.input_path`, and `compiler.input_hash` to `base:compiler` so build programs can restrict `#load` reads to declared inputs and query BLAKE3 digests of all source and loaded files. Extended `--cache` manifests (`V2`) to track `#load` files and invalidate automatically on resource edits. Added `--schedule-seed=<N>` to shuffle parallel worker queues deterministically for reproducibility verification.
