type: Fixed

**LPF buffer updates**: diagnostics refresh when an imported buffer changes or closes, and saves refresh cached disk sources. Files opened through symbolic links resolve imports from their editor paths. References to open sibling files use their buffer locations, and queued semantic replies are discarded when they become stale.
