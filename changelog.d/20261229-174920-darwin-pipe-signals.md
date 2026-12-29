type: Added

**Pipe writes on macOS**: Use `F_SETNOSIGPIPE` and `F_GETNOSIGPIPE` in `std:sys/darwin` to control broken pipe signals for one open file description.
