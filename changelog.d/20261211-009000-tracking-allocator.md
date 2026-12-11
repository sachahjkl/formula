type: Added

**A tracking allocator in `std:memory`**: `memory.Tracking_Allocator` wraps another allocator; install it with `push_context` and read `tracking_allocator_leaks` for the allocations that the program did not free, with the place of each call, in the order of the allocations, and `tracking_allocator_bad_frees` for each free of a pointer that it never gave or freed before, which it does not pass on. Its counters give the bytes allocated, freed, live and at the peak.
