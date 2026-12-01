type: Added

**A missing name waits for the build program**: in a workspace driven by `message_next`, a declaration that names what no file declares waits instead of failing. The other declarations get their `Typechecked` messages, the build program can add the missing declaration at `Typechecked_All`, and the declaration checks in the next round. With nothing added, the error stands. The messages cover every source module, not only the root. `examples/commands` is now one message loop over one workspace.
