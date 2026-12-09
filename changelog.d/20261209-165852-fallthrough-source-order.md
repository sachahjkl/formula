type: Fixed

**`fallthrough` goes into the next case of the source**: a `case:` in the middle of a `switch` is the next case of the case before it, as in Odin. Before, `fallthrough` skipped a default case in the middle and went into the next case with values.
