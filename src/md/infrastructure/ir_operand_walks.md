# IR operand walks

The opcode table tells each walk which fields hold references. Immediate fields do not take part in compaction.

Single-flag queries share the flag offset with the full decoder. The lower two bytes hold field kinds and dead-code facts.
The inliner needs only the call flag for its size limit.
The terminator query needs only the terminator flag of the last instruction. Keep these flag reads in the walk.
Keep the constant and register-class tests in the walks that use them. A constant test only needs the unsigned range check and opcode.

An operand walk keeps the order of the scalar fields and the list. It accepts a scalar or list entry only after a range check. The scratch buffer reserves three places beyond the longest list, so a walk can write a scalar candidate before deciding whether to count it.

Replacement walks stop at a live value, a removed value without a replacement, or an out-of-range value. Compaction checks a replacement result again before it marks the new target.

Compaction selects its marking walk once per procedure. When there are no pending replacements, the marking walk needs only the reference kind and the target range.
