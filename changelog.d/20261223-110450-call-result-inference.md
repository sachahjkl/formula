type: Fixed

**Result types in initializers and defaults.** Globals and parameter defaults keep the selected result type even when an argument refers to a later declaration. A `#run` default that returns `f32(4.25)` keeps its fraction.
