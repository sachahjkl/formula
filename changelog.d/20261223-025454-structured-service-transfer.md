type: Added

**Structured service transfers**: Give a local service state to a checked task with `std:threads.task_transfer`. The checker rejects reuse of the state even if the group fails or cancels the task.
