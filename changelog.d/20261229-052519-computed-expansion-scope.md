type: Fixed

**Expansion scope in computed arrays**: File-scope computed arrays enforce the caller scope of `#expand`, including at length zero. Pending groups check destinations using only results that the scope permits, without running predicates.
