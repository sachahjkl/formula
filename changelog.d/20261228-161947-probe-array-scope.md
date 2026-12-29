type: Fixed

**`compiles` checks array expressions consistently.** A constant declaration or directive around the probe no longer makes a runtime array index constant. An explicit constant declaration inside the probe still checks its own initializer.
