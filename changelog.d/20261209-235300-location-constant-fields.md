type: Fixed

**A field of a constant place has its value**: `LOC :: #location()`, then `LOC.line`, `LOC.file`, `LOC.column` or `LOC.procedure`, also with `#location(name)` and `#caller_location`; the constant had no value, so a read of its field had no type and the declaration that read it failed.
