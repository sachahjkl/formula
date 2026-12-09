type: Removed

**One code generator, and no `--no-fallback`**: each procedure now compiles through the IR in debug and `--release`, and the older backend that took the procedures that the IR refused is gone. A procedure that the IR cannot compile is now an internal compiler error that names the procedure, the construct with its line, and the line of the compiler that refused it, so the flag `--no-fallback` is removed, and so are the `generate.ast` line and the `ast` category of `formula measure`, and the frame offsets of the older backend in `formula ir`.
