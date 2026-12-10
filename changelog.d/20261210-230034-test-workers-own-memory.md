type: Fixed

**`formula test` no longer fails a file at random**: the debug and the release run of a file, which run at the same time, built their messages in one memory, so a message of one could hold the text of the other (`tests/error_help.fm` failed about one run in 20), and a worker that ended could crash another. Each worker now has its own.
