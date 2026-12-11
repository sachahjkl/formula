type: Changed

**Smaller code for the checks of a program**: the failure of a check loads its place from the read-only data, where it wrote the place on its stack, and the checks of one place in a procedure share one failure. The release code of the compiler is 13 % smaller (978,944 bytes), and the read-only data of a check holds no rebase.
