type: Fixed

**Floating destinations preserve numeric context.** Assignments, returns and literal entries give nested `#run` calculations the same floating-point context as declarations and arguments. That context reaches the result of a value block and the value arms of a conditional.
