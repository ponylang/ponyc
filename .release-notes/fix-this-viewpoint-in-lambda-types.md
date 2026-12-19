## Fix `this->` viewpoints in lambda types

Previously, `ponyc` failed to compile or misadapted `this->` viewpoints in lambda types in several positions and enclosing types:

- When `this->` appeared in a lambda type's own type-parameter constraint or default (such as `{[B: Array[this->String ref] #read](B)} val` or `{[B = this->String ref](): B} val`), `ponyc` adapted `this->` against the lambda's own receiver instead of the enclosing method's receiver.
- When a nested lambda type using `this->` appeared inside another lambda type's type parameters (such as `{[B: {(): this->String ref} val](B)} val`), `ponyc` either adapted `this->` against the outer lambda type's receiver or failed to compile with `can't reuse name '$This'`.
- When a lambda type referenced an enclosing method type parameter whose constraint used `this->` (including recursive constraints such as `fun box f[B: {(B): this->String ref} val]()`), `ponyc` failed to adapt `this->` to the enclosing method's receiver in that constraint.
- When a lambda type using `this->` appeared inside a `struct`, an `actor`, a type with a non-`ref` default capability (such as `class val`, `class box`, `class iso`, `class tag`, `trait val`, `interface tag`, or `primitive`), a `fun box` method of an object literal, or a `box` lambda literal, `ponyc` failed to compile the lambda type.

`ponyc` now compiles these lambda types and adapts `this->` to the enclosing receiver in all of these positions and enclosing types.
