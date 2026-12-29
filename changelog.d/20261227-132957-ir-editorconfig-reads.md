type: Fixed

**EditorConfig reads during IR rewrites**: `formula test --write-ir` keeps a selected source unchanged when the compiler or test harness reads it through an EditorConfig alias, in every cache mode. Independent files can still be rewritten.
