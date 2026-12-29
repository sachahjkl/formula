type: Fixed

**Reject nonconstant specialization keys before running other arguments.** A required key that reads a runtime value no longer lets another named argument hide the call error with a compile-time panic.
