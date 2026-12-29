# Resource contracts

A library declares the lifetime rule. The caller sees the error at the operation that breaks it and a note on the declaration.
Resolve contracts through checked symbols and types. Names such as `destroy`, `temp` and `clone` carry no meaning.

A local initialized with a fresh `@(unique)` struct owns the value. Copying an existing value creates two owners.
Pass its address to borrow it. A direct `@(release)` call on that address ends ownership.
An unconditional deferred release reserves cleanup but permits borrows until scope exit.
Returning the owner transfers it only if cleanup has not been reserved.

An `@(acquire)` procedure writes an owner through an address. Both acquisition and release apply to
each direct address of a unique local, independent of argument order. Other pointer arguments are borrows.
The caller can reuse a released slot. Acquiring into a live or reserved slot loses the old resource.

For a boolean acquisition, the true edge owns the result and the false edge does not. Track the test
of the call or its local result, including negation. An unchecked result still needs cleanup because the
call can succeed. Reassigning the result removes its connection to the acquisition.

Writing a field of an empty unique local starts manual construction. A partial record can represent
test data with no allocation. Permit one release, but require cleanup only after a whole value or
an explicit acquisition. After release, comparing a direct field with nil can check that cleanup
cleared the pointer. This comparison neither dereferences the pointer nor borrows the owner.

The registration block owns a deferred release, even when the call is inside a deferred block.
Join the paths inside that block before crediting cleanup. A conditional release cannot cover an
unconditional acquisition. An error-only defer does not discharge normal exits.

A return needs cleanup for all live owners. Fallthrough needs cleanup for the owners that leave the block.
Check each branch from the same incoming state. Only paths that reach the join contribute to later obligations.
A release on one path cannot discharge the obligation on another.
An expression block owns its local obligations. Check the last expression before cleanup and remember
the origin of temporary text before dropping local bindings. Conditional arms start from the same
incoming owners. A release in one arm is not a second release in the other.

A direct `@(temporary)` call supplies the origin for temporary text. Track that origin through local bindings.
Reject it in a literal or field write of a `@(retained)` struct. An unmarked producer promises an independent result.
This lets a library clone into the owner's allocator without teaching the checker its API.

An inserted expression uses the same storage and temporary origin as its checked expansion.
Keep the expansion's file and node together, including in an index receiver, key, or assignment target.
A contract check reads the recorded expansion, even for nested insertions.
Report a rejected copy or retention at the original operand. Report a use inside an expansion through its insertion site.

A `with` block tracks borrows by local symbol, including aliases declared inside an inserted statement.
Loop bindings take their origin from their own iterable. In a zip, pair each binding with its input in order.
The implicit names use the same local symbols as their named equivalents. The loop index carries no borrow.
A reference to an element keeps the origin of its iterable. A scalar copied by value does not.
Writing through a loop reference writes to its source. A reference to an independent iterable does not provide local storage for a borrow.
Walk checked expansions, unrolled `#for` bodies and selected compile-time branches. Never evaluate a directive operand again.
Resolve an inserted assignment target before deciding if it stores into a local inside the block.
Preserve the file of each operand, including the receiver, key, and value of an overloaded index assignment.
Use the source operand for an escape or release error. Keep the note on the owner's contract.
An inserted statement shares the outer cleanup scope. A generated `continue` uses the loop's file for its post statement.

A selected update, index setter or index address operator can take the receiver's address implicitly.
Reads through that address can observe later writes to the receiver, so exclude its backing local from dead-write diagnostics.
Resolve the receiver in its own file, even when the assignment binds the setter in another file.
A by-value fallback keeps dead-write tracking. An indexed update of a getter result takes the address of a temporary.
A probe cannot expose the caller's storage.

Each loop contributes the incoming state and one pass through its body. The check does not model back edges or labeled jumps.
This is a local check. It does not infer effects through pointer aliases, indirect calls or unmarked wrappers.

## Capture transfers across array loops

Build the transfer graph, entry prefix and outgoing bindings before publishing them. Restore journal entries even after storage fails.
Stop evaluating captures at the first refusal. A worker reports an abort so the main checker can retry the body.
Restore existing storage and source slots in place, even when the map cannot grow.
A site can need a projection even when the graph has no written bindings. Pointer writes stay in the join and disable exact transfer.

Keep evaluation data in scratch arenas. Copy only retained capture lists and their repeat axes into the caller's storage.
Program storage can rewind unpublished allocations when the operation has no other writers.
Keep borrowed projections and queries immutable. Their graph and sources already outlive the evaluation.

Prefix transfer grows monotonically, so equal adjacent states end the walk. Exact transfer keeps a Brent witness.
On a repeat, the remaining distance modulo the period gives the number of transfers left.
Keep only the active generations and the witness. Saturate the witness interval before doubling can wrap.

A recorded iteration has separate arenas for the current captures, the next captures and the cycle witness.
Use private binding maps and a private journal. Restore the bindings and operand maps before resetting generation storage.
Jumps retain their captures in the target iteration. Retain the view headers, repeat axes and projection paths with their captures.
Keep projected returns until the outermost replay can append them to the enclosing loop's exit journal.
Keep the file and token together through replay and nested loops. An inserted return can use a different token table from the loop.
Prepare the changed capture lists and journal capacity before publication. A refusal releases the unpublished allocations.

For an entered integer range, the first index is the lower bound in forward order.
In reverse order, it is the inclusive upper bound or one less than the exclusive upper bound.
The first index can distinguish the initial capture transfer from the repeated suffix.
A write to the index or exposure of its address disables this proof for the whole loop.
The check uses the resolved binding, so a write to a shadowing variable does not disable the proof.

## Capture transfers across switch arms

Prepare every binding of a switch edge before recording it or applying it to the current path.
Join missing headers and unknown aliases before reserving storage, source and journal slots.
Reserve the journal space for a whole arm rollback before changing the arm or restoring any binding.
If that reservation fails, the enclosing join still restores the original journal in reverse order.

Reserve room for a whole group of deferred steps before copying it into another recording.
A deferred case alternative reserves its bindings and marker together.
A deferred switch and its cases share the lifetime of the program arena.
An expression probe owns its capture targets and cannot update the caller's active iteration.

## Capture places in array views

A view keeps each possible backing place, including a repeated place such as a dynamically selected row.
Each place has the earliest possible start, the range of starts, the maximum length, and the maximum end.
Keep length and end separate: an unknown start can shorten a view without moving its end.
Reslicing changes these bounds relative to the parent view, then translates them into backing storage.
Walk chains of subviews without recursion. Keep array axes and view positions symbolic.

Indexing and iteration project the same places. A read joins captures from every known place.
A zip limits the relative positions within each view, including when its start is unknown.
Prove a loop count only if every possible input length gives the same count.
A fixed array supplies its length even when its backing place is ambiguous.
The count uses the headers captured at operand evaluation, including during replay.
An unknown origin does not hide known places, but it prevents a write from clearing their old captures.
An explicit end can bound the length even when the backing place is unknown.
Only a single exact place permits a strong write. Uncertain bounds retain the old captures.
Preserve the view header at operand evaluation; read the backing captures when the value is used.
The same rule applies when an operand reaches a slice header through a local pointer.
A slice literal uses its existing backing local, so other views can read its captures after a write.
A temporary array has a backing local when a view needs its capture places.
The loop transfer graph carries captures in backing storage. It does not carry view header changes across a back edge.
A separate replay carries header changes. Widen a repeated subview only if an active replay can still take a back edge.

A column slice has one header at each column pointer offset. Its length stays separate from those pointers.
The descriptor copies these headers by value. Copies still share the backing places.
A write to a descriptor field replaces that pointer only. A pointer read does not inherit the descriptor's index bounds.
For a row index, project the selected columns with their own strides and the saved descriptor bounds.
Save the descriptor before the index or bounds run.
Resolve a single row target before its assigned value, for both fixed storage and slices.
An assignment list stages its sources first. The scatter step never evaluates a staged source again.
Gather a row into record offsets. Scatter a row to the same column places.
The checker uses symbolic ranges for these projections. It does not walk the elements of the view.
A column slice literal uses the backing array allocated by the checker, with the column layout of its final length.
Keep each row until that length is known. If a row cannot be stored, report storage exhaustion before checking the next row.
Publish a descriptor only after its length and all tracked addresses fit. Lowering also discards an incomplete list of addresses.
Call replay translates each known column address like a pointer embedded in a record.
An unknown pointer supplies no backing place.
Returning a descriptor does not extend the lifetime of its backing storage or prove a callback escape.
