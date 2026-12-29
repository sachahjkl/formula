type: Fixed

**Switch subjects passed by reference.** If a test or guard changes the subject, later cases compare the new value. The compiler checks which cases cover that value without relying on earlier tests.
