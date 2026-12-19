## Fix nested `_` wildcards in tuple `as` casts

Previously, using `_` inside a nested tuple in an `as` cast failed to compile with `can't use '_' as a type name`. For example, `x as (Foo, (Bar, _))` and `x as (Foo, (_, _))` were rejected, even though `_` worked directly inside a top-level tuple `as` target.

Nested `_` wildcards now work at any tuple nesting depth in `as` casts. When a cast matches, the result omits `_` elements and inner tuples made only of `_`, and unwraps any remaining one-element tuple at any nesting depth. The compiler rejects a cast when no element remains overall, such as `x as (_, (_, _))`.
