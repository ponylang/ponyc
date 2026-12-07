## Fix compiler crashes and dropped methods on inherited trait method clashes

Inheriting a trait method whose name differs only by case from a `let` or `var` field, or matches or differs only by case from a file-level `use` package alias, now reports a compile error instead of crashing the compiler with an assertion failure.

Inheriting an `iftype`-specialized trait method group whose name clashes with a field, case-differing member, or file-level `use` package alias now reports the clash error directly instead of silently dropping the method group. Inheriting a trait behaviour as part of an `iftype`-specialized method group on a `class`, `primitive`, or `struct` now reports a compile error instead of accepting the behaviour on the non-actor type.
