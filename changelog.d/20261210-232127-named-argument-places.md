type: Fixed

**A named argument that takes the address of a local builds**: `start(name, place = &place)` stopped the build with an internal error ("formula can't compile the name `place`"), as did a named argument that boxes a local into an `any`, so the module root of modus did not build.
