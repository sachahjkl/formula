type: Added

**The commands as procedures**: `src/commands` (the future `formula:commands`) has one procedure for each command, `build`, `check`, `run`, `test`, `ir`, `measure`, `docs`, `fmt`, `upgrade` and `completion`, each with a record of options and no global, so a program calls `commands.build(options, reporter)` with no command line.
