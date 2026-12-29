type: Fixed

**Nested returns in indexed assignments.** The checker now accounts for changes made by an inferred key before it checks a return inside the assigned value. This also applies to explicit calls to `operator []=`.
