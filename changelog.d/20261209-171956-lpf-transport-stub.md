type: Fixed

**`std:devenv/lpf/transport` builds for Modus and freestanding targets**: its stub for these targets had the line `#+build !linux && !windows`, and `#+build` has no `&&`, so the file never built and the module stopped with an unknown type. The line is now `#+build !linux !windows`.
