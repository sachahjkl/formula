type: Changed

**Fewer bounds checks for guarded slices**: Release builds reuse unsigned offset and size guards to remove redundant slice checks. This removes two checks in the 7z archive reader.
