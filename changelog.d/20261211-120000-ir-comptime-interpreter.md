type: Changed

**`#run` and `#modify` execute exclusively on the IR interpreter.** Removed the legacy AST compile-time interpreter (`~9,200` lines); compile-time execution now shares the same SSA IR lowering as native code, uses heap-allocated call frames with no 2 MiB native-frame exhaustion on deep expressions, and raises the `#run` recursion depth limit to 1024 nested calls.
