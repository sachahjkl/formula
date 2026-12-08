type: Fixed

**Untyped float and integer coercion into `Maybe(T)` / union variants in debug codegen.** `emit_expr_to_type` now converts the source expression to the matched union variant type (`vtid`) instead of storing raw `Untyped_Float` (`f64`) bits into an `f32` variant slot.
