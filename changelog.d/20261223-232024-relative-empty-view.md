type: Fixed

**Empty relative slices keep their address.** After a conversion or copy, `raw_data` returns the original address even when the slice has length zero.
