type: Fixed

**A selected overload keeps the types created by its constraints.** A generic record first used in `#modify` has the same identity in the result and in later calls. Repeated specializations share their static variables.
