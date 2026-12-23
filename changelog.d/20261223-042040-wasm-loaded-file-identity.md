type: Fixed

**Loaded file identity on WebAssembly**: Each loaded file has its own writable bytes. Strings, slices and aggregate fields that view the same file share those bytes, including views that start inside the file.
