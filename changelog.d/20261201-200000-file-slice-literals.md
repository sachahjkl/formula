type: Added

**Slice literals at the level of the file**: `NAMES := [][]string{{"a"}, {}}` keeps its elements in the data of the program, as in Odin, in rodata with `@(rodata)`.
