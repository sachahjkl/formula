type: Changed

**Reuse checked calls in parallel Perf builds.** Workers can reuse complete procedure bodies with direct calls and integer constants after checking their dependencies. The editor collects local references and loop declarations in one pass.
