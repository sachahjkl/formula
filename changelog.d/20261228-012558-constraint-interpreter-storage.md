type: Fixed

**Overload selection stops on storage failure.** If the compiler cannot run a constraint or save its result, it reports the error at the call. It no longer selects another overload.
