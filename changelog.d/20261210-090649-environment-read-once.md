type: Changed

**`std:os.lookup_env` reads the environment once on Linux**: the environment that the process started with is read and kept at the first lookup, instead of at each one. In a nix shell, a build of the compiler costs 15 M instructions less.
