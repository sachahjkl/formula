type: Fixed

**Keep completed `#run` results in declarations.** Checking an array constant, a field length or a file-level `#if` again no longer repeats the same call. A field length can use a procedure that reads a global before its type check.
