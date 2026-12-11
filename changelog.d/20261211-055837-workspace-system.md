type: Added

**A build program states the system of its workspace**: `compiler.workspace_set_system(w, .Freestanding)` compiles a workspace for no system, whatever system runs the build, and `compiler.workspace_system(w)` gives it. The EFI writer (`pe.file`, `pe.write`) refuses a workspace of another system with an error at its call that says what to set, through `compiler.error(place, message, help)`, which a build program can call too.
