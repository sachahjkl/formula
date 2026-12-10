type: Fixed

**The checker reads the order of each atomic**: in the intrinsics and in the methods of `Atomic(T)`, an order is a constant member of `Atomic_Memory_Order` that the operation takes, as in Odin and C11. A load takes no `.Release` or `.Acq_Rel`, a store no `.Consume`, `.Acquire` or `.Acq_Rel`, and a fence no `.Relaxed` or `.Consume`. The failure order of a compare-exchange reads no more than its success order. `atomic_store_explicit(p, v, .Bogus)` passed the check; it gives `` `.Bogus` is not an atomic order ``.
