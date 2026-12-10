type: Fixed

**`#config(NAME, default)` with a float default has the type `f64`**: `#config(HALF, 2.5)` stopped the build with an internal error in a procedure and was a string in a variable of the file. `--define NAME=value` is read as the type of the default, and a value that does not parse as it is an error that names the define and the type (`the define \`COUNT=abc\` is no \`int\``), where an integer define that did not parse made the `#config` a string with no error. A boolean `#config` reads `true` or `false`.
