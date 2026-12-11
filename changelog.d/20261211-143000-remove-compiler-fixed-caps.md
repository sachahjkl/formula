type: Changed

**Removed fixed caps on compiler collections, defines, `#load` files, workspaces, and CLI arguments.** Replaced fixed-size arrays (`MAX_COLLECTIONS`, `MAX_DEFINES`, `MAX_DECLARED_INPUTS`, `MAX_LOADED_FILES`, `MAX_MODIFICATION_RECORDS`, `WS_MAX_COUNT`, `MAX_CLI_ARGS`, `EXEC_MAX_ARGS`) with arena-grown dynamic slices.
