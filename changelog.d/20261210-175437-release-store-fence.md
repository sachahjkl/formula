type: Fixed

**A relaxed or release atomic store runs no fence**: `place.store(v, .Release)` and `atomic_store_explicit(p, v, .Relaxed)` are one `mov` on x86, which already orders a store as a release. They ran an `mfence` after the store, as a sequentially consistent store does: in a loop of release stores, 45 cycles for each store, where the store alone takes 0.6.
