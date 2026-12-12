# Resource contracts

A library declares the lifetime rule. The caller sees the error at the operation that breaks it and a note on the declaration.
Resolve contracts through checked symbols and types. Names such as `destroy`, `temp` and `clone` carry no meaning.

A local initialized with a fresh `@(unique)` struct owns the value. Copying an existing value creates two owners.
Pass its address to borrow it. A direct `@(release)` call on that address ends ownership.
An unconditional deferred release reserves cleanup but permits borrows until scope exit.
Returning the owner transfers it only if cleanup has not been reserved.

A return needs cleanup for all live owners. Fallthrough needs cleanup for the owners that leave the block.
Check each branch from the same incoming state. Only paths that reach the join contribute to later obligations.
A release on one path cannot discharge the obligation on another.

A direct `@(temporary)` call supplies the origin for temporary text. Track that origin through local bindings.
Reject it in a literal or field write of a `@(retained)` struct. An unmarked producer promises an independent result.
This lets a library clone into the owner's allocator without teaching the checker its API.

Each loop contributes the incoming state and one pass through its body. The check does not model back edges or labeled jumps.
This is a local check. It does not infer effects through pointer aliases, indirect calls or unmarked wrappers.
