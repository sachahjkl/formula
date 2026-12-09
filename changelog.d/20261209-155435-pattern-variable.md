type: Fixed

**A variable in a pattern is an error**: `case Point{x = limit}` where `limit` is a variable reports "a pattern compares constants; compare a variable in a guard", and `x is Point{x = n}` reports "x is P binds no name". Before, both made a new name that matched any value, so the case was always taken.
