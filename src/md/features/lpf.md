# LPF bindings

Install the language association with the compiler. Editors discover it through LPF without knowing the compiler's name or extensions.

Hover and definition queries must agree even when two scopes use the same name.
Use the checked file's node bindings before module lookup. The checker gives each local a separate ID and a concrete type.
The local name is a slice of the declaration source. Only report its location when that slice belongs to the queried file.
Resolve these queries on demand so the ordinary diagnostic path pays no indexing cost.
