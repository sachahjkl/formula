type: Changed

**Removed fixed caps on declaration notes, path components, and CLI defines/collections.** Replaced fixed-size caps (`DECL_MAX_NOTES`, `PATH_MAX_COMPONENTS`, `MAX_CLI_COLLECTIONS`, `MAX_CLI_DEFINES`) with stack fast-paths and arena-grown slices.
