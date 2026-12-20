type: Fixed

**Returning copied callbacks**: E5051 now detects local captures that reach a return through successive copies across loop iterations. The check accounts for simultaneous assignments and known iteration limits.
