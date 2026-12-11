type: Fixed

**Check binary operands in untyped module constants and name nil pointer expressions in `#run`.** Module constants without a declared type now reject invalid binary operand combinations (such as `X :: true + 1`, `1 << true`, or `true == 1`) with the same error as a procedure body, and `#run` nil-pointer traps now name bare identifiers and field chains (`` `head` is nil ``, `` `node.next` is nil ``) instead of only the pointer type.
