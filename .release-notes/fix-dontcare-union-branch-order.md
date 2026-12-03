## Fix branch-order-dependent union types for control flow with untyped `_`

Previously, statement-position control flow with an untyped `_` branch (or a tuple containing `_`) produced different union types depending on branch order. Swapping branches could cause numeric literal inference to fail on valid code, or cause `ponyc` to accept an invalid `recover` capability. Separately, casting a concrete tuple to a tuple type containing `_` (such as `a as (_, String)`) reported `Cannot cast to same type` instead of `Cannot cast to subtype`.

`ponyc` now infers numeric literals and enforces `recover` capability checks consistently across control-flow constructs regardless of branch order, and reports `Cannot cast to subtype` for redundant casts to tuple types containing `_`.
