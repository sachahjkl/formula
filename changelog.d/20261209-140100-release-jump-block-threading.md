type: Fixed

**Wrong slice lengths in release mode**: a procedure with a two-part early return, then a loop over a slice, read the slice length from an unwritten frame slot. A C-linked `--emit-obj` program saw a wrong `os.args` length because of this.
