type: Fixed

**Metal submission checks**: Offscreen rendering rejects invalid draws and command lists above the device's buffer limit without changing the output. Clear-only passes skip command uploads. In `std:sys/darwin/metal`, the unsigned Objective-C getter is now `get_unsigned` instead of `status`.
