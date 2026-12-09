type: Fixed

**A `#run` after an unrelated error runs**: any earlier error of the program made each later `#run` that called a procedure fail with "error checking procedure body for #run"; only an error of the body that it runs stops it now.
