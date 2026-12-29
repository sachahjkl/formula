type: Fixed

**Late constants in procedure constraints**: If `#modify` or `where` needs a constant declared later with `#run`, the compiler now retries the same candidate. It publishes the selected procedure's constraint effects once.
