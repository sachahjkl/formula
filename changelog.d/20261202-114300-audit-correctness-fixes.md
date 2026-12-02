type: Fixed

**Release optimizer, backend, and output correctness fixes**: fixed miscompilations in f64 vector pairing (dependent lanes, dual sum/op roles, shared earliest loads, and store/load crossing), jump-table switch loop headers, non-fused branch comparisons, volatile stores and aggregate loads, parameter sub-place address-taking (`&param.field`, `&param[i]`, `param[:]`), `u128` enumerated array indexing, ELF wrapper segment/rebase validation, PE empty-binding validation, and EFI relocation checks.
