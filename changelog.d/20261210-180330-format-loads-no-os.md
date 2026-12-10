type: Changed

**A program that imports `std:format` and not `std:os` no longer holds `std:os`**: the console output of `std:format` imported `std:os` and used nothing of it, so each such program held the heap and the thread arena of `std:os` (22 KiB of a program that prints one line on Linux). Such a program now has no default allocator, as `std:os` is absent; if it calls `format.to_string` or `format.temp` with the allocators of the context, it imports `std:os` or sets its allocators.
