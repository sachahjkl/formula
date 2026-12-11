type: Changed

**An `assert` with no message names its condition**: its handler gets "the assertion `count == 0` failed", where it got an empty message. The place of a failed `assert`, `panic` and `unreachable()` is the name of the call, where it was its `(`.
