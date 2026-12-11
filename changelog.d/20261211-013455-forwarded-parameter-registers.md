type: Changed

**A procedure that passes a string or another aggregate of two registers on to a call no longer stages the arguments of that call on the stack.** The call loads the aggregate into its registers from the place where the procedure keeps it. `formula check` of the compiler runs 0.47% fewer instructions.
