type: Fixed

**Polymorphic candidates with an incompatible argument**: A procedure group or expansion no longer evaluates the `#modify` or `where` constraints of a candidate whose known argument cannot pass a fixed parameter. The checker selects the next candidate without a diagnostic and keeps faults from constraints that it actually reaches.
