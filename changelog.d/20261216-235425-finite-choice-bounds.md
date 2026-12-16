type: Changed

**Fewer bounds checks in release builds**: the compiler removes a check against a constant limit when every possible index or slice endpoint fits. This removes six checks across the ELF, PE and JSON standard library modules.
