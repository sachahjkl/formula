type: Changed

**Reuse more checks in generic procedures.** Perf can replay slice element returns and reuse parameter reads in allocation calls. It checks direct field positions against the current structure and resolves moved fields again.
