# Reverse dependencies for integer edits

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
