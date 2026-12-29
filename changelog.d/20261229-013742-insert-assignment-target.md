type: Fixed

**Assignment targets in `#insert`**: The compiler rejects writes to protected bindings and outer variables in parallel loops through an inserted name. It reports unread writes through inserted names and in assignments with more than four targets.
