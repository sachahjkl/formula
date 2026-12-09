type: Fixed

**`==` on two cstrings compares their bytes again in every procedure**: a procedure that compiled through the IR compared the two pointers, so two equal texts at two addresses were not equal; now each mode compares the bytes up to the NUL, as the rest of the compiler always did.
