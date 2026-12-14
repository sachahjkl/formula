type: Added

**Search arrays and slices.** `find &p in players where p.id == id` returns a pointer to the first match or nil. `std:slice` adds `first`, `last`, `count`, `argmin` and `argmax`. Copied results include a presence flag.
