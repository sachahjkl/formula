type: Fixed

**A float division by zero gives an infinity or a NaN in a constant too**: `POSITIVE :: 1.0 / 0.0` is the infinity, as the code and `#run` give, where the compiler stopped with an internal error at its use, and a constant of a body gave an error of `#run`.
