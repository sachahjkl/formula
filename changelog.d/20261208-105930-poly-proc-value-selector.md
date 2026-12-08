type: Fixed

**Polymorphic procedure values through module and scope selectors.** Passing or assigning an imported polymorphic procedure (`mod.arena_grow`), a `#expand` scope-selected polymorphic procedure, or a local polymorphic procedure where a procedure type is expected now monomorphizes the procedure instead of leaving the unemitted polymorphic template symbol on the AST node.
