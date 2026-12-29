type: Fixed

**The seed checks floating operands in either order.** Arithmetic with a typed `f32` now rejects finite untyped operands outside its range. Two untyped operands can still cancel before conversion.
