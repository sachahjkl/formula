type: Fixed

**Array literal length and keyed-index validation.** Reject fixed-size array literals with excess positional elements or out-of-bounds constant keyed indices during typechecking instead of overflowing the backing slot in codegen.
