type: Fixed

**Check service state passed to workers.** A verified task group can borrow exclusive, read-only or atomic service state until its workers finish. The checker refuses unproven transfers and loans of the caller's thread-local state.
