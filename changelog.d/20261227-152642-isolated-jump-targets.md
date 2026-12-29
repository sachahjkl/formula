type: Fixed

**Isolated jump targets**: Deferred statements, expansions, `#run` operands and static local initializers get their own jump targets. Their labels cannot replace the enclosing code's labels.
