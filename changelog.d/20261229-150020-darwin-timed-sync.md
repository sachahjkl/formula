type: Fixed

**Timed waits on Darwin**: Futex and condition waits no longer report an error as a wake. Retries keep the original deadline, and semaphore waits can consume a permit available at expiry.
