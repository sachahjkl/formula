type: Added

**First-class compile-time `Scope`, `#scope_caller`, and `#expand` macros**: Hygienic inline `#expand` procedures now support explicit compile-time-only `Scope` parameters defaulted to `#scope_caller`, composable multi-level scope forwarding, upward (`c.name`) and exact-scope (`c.#local.name`) lookup for reads/writes/address-of, caller-block `defer` attachment, value-returning and polymorphic `#expand` macros, and full execution in debug, `--release`, and `#run`.
