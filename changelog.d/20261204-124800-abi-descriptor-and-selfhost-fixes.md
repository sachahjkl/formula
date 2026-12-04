type: Changed

**Data-driven calling conventions (stage 1) and self-hosted compiler fixes**: replaced scattered calling-convention booleans and hardcoded register tables in `src/checker/` and `src/codegen/` with a single typed `Calling_Convention` enum and `Abi_Descriptor` table (`src/codegen/abi.fm`). Also fixed local `const` compound arrays and structs inside procedures (emitting them into `.rodata` with string relocations), module-qualified distinct integer and float constant conversions, and argument clobbering across nested inlined calls in `--release` mode.
