type: Fixed

**Dead writes in indexed assignments.** A0002 now accounts for reads and writes in an inferred key before the assigned value. This also applies to explicit calls to `operator []=`.
