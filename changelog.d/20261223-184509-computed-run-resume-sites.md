type: Fixed

**Resuming compile-time calls in computed arrays**: Each element resumes its own `#run` when a dependency becomes ready. Effects already executed by that call do not run again.
