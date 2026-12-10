type: Changed

**`formula check` searches each name of a procedure once**: the check of a name looked it up twice in the names in scope, and a name that is no local read each of them twice. `formula check` of the compiler (`src/driver`, one thread) runs 3.4 % fewer instructions.
