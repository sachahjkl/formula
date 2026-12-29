type: Fixed

**Numeric operands of overloaded operators**: A division under `#run` keeps the operator parameter type when a conditional alternative fixes its result through direct `#modify` assignments. The compiler runs the modifier only for the selected call.
