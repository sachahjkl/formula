type: Fixed

**Each thread of a Windows executable has its own thread-local variables**: an executable of `--target windows` gave all its threads one copy of each `@(thread_local)` variable; now it carries a TLS directory, from which Windows gives each thread its own copy, zero when the thread starts.
