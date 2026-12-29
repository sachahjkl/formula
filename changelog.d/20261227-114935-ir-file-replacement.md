type: Fixed

**IR file replacement.** `build --emit ir` and `test --write-ir` finish the new file before replacing the old one. They reject linked or locked destinations and preserve the original file if they cannot retain its permissions.
