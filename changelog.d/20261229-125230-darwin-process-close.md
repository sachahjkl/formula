type: Fixed

**Process groups on macOS**: `os.process_kill` and `os.process_close` now succeed when only the exited group leader remains. Closing the handle also releases the child after a signal error.
