type: Fixed

**Wrong code from loop-header jump threading and narrow unsigned subtractions converted to signed.** Jump threading in `--release` could remove a join block whose phi value was still read on a later loop back-edge, leaving an undefined operand; and converting a narrow unsigned subtraction (such as `i32(u32(0) - x)`) to a signed type could skip sign extension in debug and release. Both now produce the exact value.
