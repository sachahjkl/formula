type: Changed

**Pure-Formula project tool replaces Odin tool (`tools/formula/`)**: Completed `tools/formula_fm/` with full `build`, `test`, `selfhost_test` (3-stage, `--release` fixed point, PE32+, Modus v9 live execution, and `formula_fm_stage2`), `self_tool`, `measure`, `efi-run`, `fuzz`, `translate`, `modus_tests`, `docs`, `site`, `package`, `sanitize`, and `bench` commands; switched Linux CI, Windows CI, release, site workflows, and Nix `checks.project` to zero-Odin pure-Formula bootstrap; and deleted `tools/formula/`.
