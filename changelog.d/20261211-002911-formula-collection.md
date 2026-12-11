type: Added

**The compiler as a library**: a program imports `formula:checker`, `formula:ir`, `formula:backend` and the other modules of the compiler with no `--collection`, as `formula:` names the source of the compiler that a release ships in `src/`, beside `library/`. The collection changes with each release, with no promise of stability.
