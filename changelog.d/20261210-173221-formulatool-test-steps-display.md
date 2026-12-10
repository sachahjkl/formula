type: Changed

**`formulatool test` shows each step as one line, as `formula test` shows a file.** On a terminal, a live region shows the bar of the steps and the step that runs; each step ends with `✓` and its time, `✗` and its exit code, or `·` and the step that it needed. The counts and the time follow, then the log of each step that failed under `FAIL`. The log of a step that passed stays in `build/test_steps/<step>.log`: the suite printed 615 lines, it now prints one for each step. The seed chain is the first step, `seed`.
