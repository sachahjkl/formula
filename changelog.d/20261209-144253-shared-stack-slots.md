type: Fixed

**Large locals that are never live together share their stack space again**: two locals of 64 bytes or more in sequential scopes, or read only before the next one is declared, take one place in the frame in debug and release builds. A procedure that fills six 64 KiB buffers one after the other has a frame of 64 KiB, not 384 KiB.
