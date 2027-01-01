type: Fixed

**Darwin standard stream inheritance**: Selecting a descriptor to pass to a child no longer passes unrelated close-on-exec pipes in standard stream slots. Explicit redirections still pass the requested files.
