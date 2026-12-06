type: Added

**Segregated slab heap allocator and `os.page_allocator()`**: `os.heap_allocator()` now allocates 16 B to 16 KiB blocks from thread-safe segregated size-class slabs carved from 64 KiB and 256 KiB chunks instead of issuing one 4 KiB OS mapping per small allocation (100,000 live 12-byte allocations take 4.82 MiB RSS and 0 extra VMAs instead of ~400 MiB and 100,000 VMAs, and reuse cycles are ~20x faster). Raw OS virtual memory mappings remain available via `os.page_allocator()`.
