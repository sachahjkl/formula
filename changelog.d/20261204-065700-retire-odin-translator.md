type: Removed

**Retired `tools/translate` and Odin compiler dependency**: Removed `tools/translate/main.odin`, the `sachahjkl/Odin` compiler from `flake.nix` and the dev shell, and the `formula_fm translate` subcommand. Formula now pins zero-Odin Modus (`e65c59be88a71bd4d16db7741668796a3b4d858a`) and stages native `.fm` Modus sources directly in `formula_fm modus_stage` and `formula_fm modus_tests` with zero Odin tools or compiler dependencies.
