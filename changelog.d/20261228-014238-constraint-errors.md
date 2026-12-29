type: Fixed

**Report errors during procedure group selection.** A failed `#run`, invalid `#modify` block or attempt to change an existing workspace now stops selection. A constraint that returns `false` still permits the next member. `is_constant` returns `false` when a constraint needs a new `#run`.
