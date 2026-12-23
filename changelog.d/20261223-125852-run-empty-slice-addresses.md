type: Fixed

**Empty slices keep their address after `#run`**: Empty views retain their offset into the original storage, including at the end. Nil slices keep a null address.
