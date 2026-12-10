type: Fixed

**A failed bounds check that release inlines into a procedure with no other call reports its error**: the inliner did not keep the register of the context for it, so the report read a value of the caller as the context and the program crashed with no message; it now calls the handler of the context with the message and the place of the check.
