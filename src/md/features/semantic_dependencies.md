# Reverse dependencies for semantic answers

A verified syntax index owns the sorted answers and their reverse edges. Each edge maps a file and token slot to an answer ordinal.
Token slots survive changes in decimal width. Byte positions do not. Keep these coordinates local to the exact parent and child file tables.
Never serialize the accelerator or use a pointer as a durable identity.

Track literal operands and the integer tokens in directly observed constant declarations.
A changed constant can invalidate several answers in other files. A changed procedure body leaves its callers eligible.
Recheck call signatures, visibility, effects, constant values and local bindings during replay.
Those checks cover indirect changes, including changes in active declarations.
Keep unsupported answers on the ordinary path in edited files.

Build the index after sorting answers. Publish only complete edges. Mark affected answers once before checking the child.
The parent stays immutable for a sibling edit. Rebuild edges from the current program so no symbol or parent allocation escapes.
If the proof, index or scratch allocation is missing, keep the ordinary file checks.

## Direct calls and constant bindings

Group the users of a public declaration by caller file. File-private visibility makes the file part of a lookup.
Save the name token slot, not the spelling. A verified rename changes the name at the same slot.
Sort the answer ordinals within each group. Repeated reads in one answer need one invalidation.

After declaration resolution and before the body workers start, resolve each group against the new file scope.
A different public declaration invalidates the group even if its value and type match.
For the same procedure identity compare the calling convention, purity, ordered parameter types and single result.
Record scalar, pointer and slice descriptions instead of program-local type numbers. A body edit alone preserves the group.

Use these checks only to reject stale answers early. Replay still checks individual sites, argument bindings, captures and effects.
Bodies requested during declaration resolution use the same site checks even before group validation.
A plain build without an index skips the group walk. Keep the table in the verified revision arena.
