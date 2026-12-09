type: Fixed

**A procedure with more than 512 locals compiles**: the checker kept only the first 512 names in scope, so a later use of a local gave "undeclared identifier".
