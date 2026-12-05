type: Fixed

**Deep floating-point expression spilling in `--release`**: `emit_expr_float_xmm` preserves all live caller XMM scratch registers (`xmm0`..`xmm3`) when spilling nested floating-point expressions or falling back to scalar evaluation, fixing release miscompilation of nested formulas such as `math.sinh(1.25)`.
