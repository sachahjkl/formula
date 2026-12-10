type: Fixed

**`formula build src/driver --target modus` builds the compiler for Modus**: it stopped at `executable_open`, which had a form for Linux and Windows only. A compiler that runs on Modus has no identity of its executable, so it caches nothing.
