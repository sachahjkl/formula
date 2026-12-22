type: Changed

**Reduce repeated body checks in parallel builds.** Workers retry a missing specialization only after the instance table changes at its lookup slot. Calls that stop at an expansion go directly to the serial checker.
