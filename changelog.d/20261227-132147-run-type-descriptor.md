type: Fixed

**Type descriptors in `#run`**: A direct call to `type_info` with a valid constant type now returns the descriptor. Descriptors saved before their notes are read expose the completed notes to constant expressions, later runs and native code.
