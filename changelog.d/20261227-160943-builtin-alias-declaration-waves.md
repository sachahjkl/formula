type: Fixed

**Builtin aliases in declaration waves**: Aliases now use declarations supplied by pending conditions and insertions. If a generator uses a builtin alias and then shadows its target, the compiler reports the cycle at the alias initializer.
