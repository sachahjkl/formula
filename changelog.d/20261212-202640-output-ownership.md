type: Added

**Track unique resources initialized through output pointers.** Mark the initializer with `@(acquire)` and the cleanup procedure with `@(release)`. Formula checks local addresses in any argument position and recognizes cleanup inside deferred blocks.
