type: Fixed

**Page allocation contracts.** On Linux and Windows, `#no_alloc` rejects allocating, reserving, and committing pages through the standard library. Freeing pages with `os.memory_free` remains allowed.
