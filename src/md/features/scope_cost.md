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
