type: Added

**Typed compile-time `@(...)` notes and `base:compiler` introspection**: Attach any compile-time constant Formula struct, expression, or zero-sized marker type via `@(...)` to top-level declarations, struct fields, enum variants, and procedure parameters, and query typed note values, fields, variants, and source spans from `#run` and `#insert` with zero runtime overhead (`compiler.type_field_note`, `compiler.type_note`, `compiler.enum_variant_note`, `compiler.type_source_span`, plus `json.Field` and `json.Skip`).
