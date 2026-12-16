type: Changed

**Default allocators on Linux and Windows.** Programs can use the heap and temporary arena without importing `std:os`. A `#context_default` declaration replaces only the selected allocator.
