type: Fixed

**Compile-time execution errors.** If the interpreter runs out of space for a `#run` or `#modify` call, it reports E7057. An allocation failure in the program still returns `.Out_Of_Memory` to the program.
