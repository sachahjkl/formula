type: Fixed

**`--release` SROA liveness and inlined struct parameter stack lifetime**: Fixed `regalloc` leaf liveness across field-initializer calls in SROA compound literals (`ra_walk_sroa_assign`) and preserved inlined struct parameter stack slots across `reset_statement_stack` via `Inline_Frame.body_stack_delta`, plus `Expr_Slice` non-pure `lo` liveness and tuple-argument inlining guards.
