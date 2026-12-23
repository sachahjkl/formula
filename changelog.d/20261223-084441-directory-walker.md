type: Fixed

**Directory walks report incomplete results.** Source import and export now process trees deeper than 128 levels.
The standard library walker reports the first error and its path. Use `walker_skip` to skip a directory before opening it.
`os.directory_contains` checks whether two normalized paths name the same directory or a directory and its descendant.
LPF discards the library index if traversal fails.
