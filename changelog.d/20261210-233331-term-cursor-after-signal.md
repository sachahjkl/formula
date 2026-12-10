type: Fixed

**The cursor comes back when a signal stops a program**: Ctrl-C or `kill` during a live region of `std:term`, as the progress of `formula build`, or during a prompt, left the terminal with no cursor, or with no echo. `std:term` now shows the cursor and restores the input before the program ends by its signal.
