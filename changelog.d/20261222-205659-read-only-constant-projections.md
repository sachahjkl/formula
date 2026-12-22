type: Fixed

**Constant projections**: Reading a field of a constant column row no longer builds a temporary record. The compiler can read the field without retrying the check on its main thread.
