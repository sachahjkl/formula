type: Fixed

**A fault in a constant is one error, with one text**: an unreadable `#load` in a module constant is reported once, where each read reported it again, and a division of constants by zero is `a division of constants by zero` once, where a `return 1 / 0` gave a second error and a local constant gave `division by zero in #run`.
