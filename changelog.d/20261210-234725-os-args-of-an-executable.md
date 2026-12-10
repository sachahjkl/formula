type: Fixed

**`os.args` holds the arguments of an executable**: a program of `formula build` read an empty `os.args` on Linux and on Windows, and only `os.command_line_arguments` gave its arguments. Now the start of the executable fills `os.args` before `main`, as the start of an object does.
