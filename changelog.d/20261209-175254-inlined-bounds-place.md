type: Fixed

**A failed bounds check reports its own place in release builds**: when release inlined a procedure into its caller, the handler of the context got the name of the caller, and, for a procedure of another file, a wrong line. It now gets the procedure and the line of the check.
