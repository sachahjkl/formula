type: Changed

**Scoped services**: Replace every marked operation of a module with one provider. Providers can call other bound services through direct helpers. The compiler rejects recursive service dispatch and attempts to retain borrowed state.
