type: Fixed

**Writable data in native objects**: Objects without `main` preserve the values and addresses of slice elements in writable storage. If an initializer needs execution, the compiler reports `E7096` at its source.
