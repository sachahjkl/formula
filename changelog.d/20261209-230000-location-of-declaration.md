type: Added

**`#location(name)`**: as in Odin, it gives the `Source_Place` of a declaration, also `#location(module.name)`: its file, the line and the column of its name, and the name of a procedure. `testing.place_below(#location(divide), 1)` names the first line of the body of `divide`, so the place of a trap test moves with the code.
