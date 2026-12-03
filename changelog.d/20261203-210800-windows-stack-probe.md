type: Fixed

**Stack guard-page probing for large frames (`>= 4096` bytes)**: Emit an inline descending 4 KiB stack-probe loop in `x64_prologue` whenever a procedure's frame is at least one page, preventing `STATUS_ACCESS_VIOLATION` (`0xC0000005`) on Windows and guard-page stacks when allocating multi-page stack buffers.
