type: Fixed

**Rotations and saturation in `#run`**: without an integer context, both operations use the width of `int` even when an operand contains a call.
