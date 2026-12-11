type: Changed

**A thread-local variable takes no value**: `@(thread_local) count := 5` is an error, as each thread starts with zeros in its copy. An object dropped such a value with no error, and an executable kept it once for all its threads.
