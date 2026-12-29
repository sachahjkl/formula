type: Fixed

**Dead writes in loops**: A0002 recognizes reads on the next iteration, including reads from inserted code and assignment target addresses. Reads of shadowing variables and unreachable reads do not hide the warning.
