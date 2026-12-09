type: Fixed

**A constant that names a module its file does not import is an error**: `OFFSET :: i32(other.VALUE)` in a file without `#import "other"` passed the check, and each use of `OFFSET` read 0; the check now reports `undeclared identifier` at the name of the module.
