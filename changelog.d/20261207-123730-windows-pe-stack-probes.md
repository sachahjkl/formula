type: Fixed

**Windows PE32+ guard-page stack probes**: Windows executables now use an `8 MiB` virtual stack reserve and `4 KiB` initial commit paired with prologue guard-page probes so multi-page stack frames commit safely on demand.
