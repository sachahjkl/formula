type: Changed

**A recursion of `#run` code reaches 151 nested calls**, where it stopped at 48: a call of the interpreter keeps its arguments beside the stack, so each level holds 13 KiB of native frames instead of 36. The limit follows from the frames that the built compiler takes, and a recursion past it stops with the same error, "#run recursion reached 151 nested calls in `name`".
