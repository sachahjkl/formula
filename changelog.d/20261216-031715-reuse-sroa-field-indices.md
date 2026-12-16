type: Changed

**Faster release builds.** The compiler reuses stack-slot field indices during scalar replacement. A single-threaded release build of the compiler uses 0.69% fewer user-space instructions.
