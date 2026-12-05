type: Fixed

**Polymorphic type layout scope isolation**: fixed a stack-overflow crash in the self-hosted typechecker when laying out a module-scope struct, type alias, or constant referenced inside a polymorphic type instantiation whose type parameter shadowed a module-level name.
