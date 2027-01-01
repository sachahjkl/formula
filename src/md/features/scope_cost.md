# Local scope indexing

The checker can put a loop after its uses in node order. The loop token
identifies both the value and the index, even for an explicit index name.
Specializations also share source tokens. Resolve all loop declarations
before assigning targets to references.

Scan each checked symbol table once. Keep only the token and local number
of each reference in scratch memory. Resolve these pairs in file order.
The result owns its target storage. A previous index supplies only a hint
for the declaration slot. Check the current spelling's source offset and
length, and search the current tokens on a miss. A rename can change a
local binding even when the file text stays the same.

## Active body bindings

After activation, every live binding stays in its bucket until its scope ends.
Bucket heads and links use one-based binding indexes at the width of the live count.
The links survive binding storage growth and probe copies because the indexes stay the same.
A push that cannot reserve storage leaves the bucket heads and live count unchanged.
Exiting a scope restores each bucket head in reverse publication order, including after a large scope.

The lexical parent controls name lookup. The enclosing scope restores the
entry context on exit. An expansion has no lexical parent, but its enclosing
scope is the caller. Depth zero and depth one share the body root.
An inserted iterator body looks up names in the caller and exits into the traversal.
Reserve a lexical record before changing depth or the active context. If
entry fails, report E5004 and leave the caller in its scope. Only a
successful entry has a matching exit.

## Nested procedures

Each declaration sees the constants through its own name. Copying that
prefix into every sibling and replaying it at body entry both take quadratic
space. Share the lexical prefix instead. The body and the evaluator
borrow the same prefix and keep their new bindings separate.

Capture binding identity and lexical order at declaration time. A name scan
cannot recover shadowed bindings or distinguish a reused symbol slot.
Keep the capture cursor with the body so a probe can fork it. Exiting a
block drops the cursor's suffix without changing any published scope.
An expansion sees only the bindings of its lexical root.

A body without hygienic scopes reads captured constants from the body root.
If both the live constant list and that root's capture list are empty, a
constant lookup can return before the scope walk. Hygienic scopes still
follow their lexical parents, even when the live constant list is empty.

An ordered inquiry can make one more run available on each replay.
The run's saved result belongs to the concrete declaration. Completing its capture
keeps the same lexical order and all later links. Rebuilding the suffix after
every completion retains quadratic storage for interleaved declarations.

An initializer can fold after a different run supplies its input. The probe owns
that value until execution keeps the declaration. If a probe lends the value to
a capture, restore the unresolved binding before releasing the slot.
The next lookup must see either the published value or the original dependency.

## Probe scratch

The program owns its idle probe records. A code view does not borrow this pool.
An image view owns a separate pool and destroys it before its auxiliary arena.
Workers defer checks that require a probe to the coordinator.

A probe owns the copy of the caller's spilled bindings and its expression stacks.
A nested probe starts with empty stacks, even if its caller has pending expressions.
Clear this scratch after restoring the caller, including when a check runs out of storage.
A failed allocation reports E5004 without changing the caller's bindings or stacks.
Keep the caller's live lexical records intact. Reused slots belong to the
probe only beyond the caller's live boundary. A numeric peer changes the
active scope without lowering that boundary. Growth changes only the
probe's copy of the lexical storage pointer and capacity.
