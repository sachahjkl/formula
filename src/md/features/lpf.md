# LPF bindings

Install the language association with the compiler. Editors discover it through LPF without knowing the compiler's name or extensions.

An editor opens a file, but a collection import loads a module. Check the containing module for a file inside a collection.
Keep the document override, diagnostics and import aliases tied to the exact file. Sibling declarations share the module scope.
Use the compiler's target selection. A buffer without a disk entry or a file excluded by its build tags still needs its own check.
Never use the first sibling as the active file if the loader did not reach the document.

Hover and definition queries must agree even when two scopes use the same name.
Use the checked file's node bindings before module lookup. The checker gives each local a separate ID and a concrete type.
The local name is a slice of the declaration source. Only report its location when that slice belongs to the queried file.
Resolve these queries on demand so the ordinary diagnostic path pays no indexing cost.
