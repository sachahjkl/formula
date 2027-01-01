type: Fixed

**Static data alignment on Darwin arm64.** Mach-O executables and objects preserve the alignment of constants and globals. Builds reject static alignment above the run-time limit of 16 KiB. Each embedded file uses the alignment of its own views.
