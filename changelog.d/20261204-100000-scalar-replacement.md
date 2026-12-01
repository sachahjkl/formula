type: Added

**Local records in registers in the release mode**: a local variable whose address does not escape (a record, an integer, a float) lives in registers instead of on the stack, field by field. A loop over a local record of two fields runs in 0.79 s instead of 1.52 s in debug.
