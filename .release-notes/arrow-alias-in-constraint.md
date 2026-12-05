## Fix a crash on a type alias to an arrow type in a constraint

An arrow type can't be a type parameter's constraint, and `ponyc` rejects one written there. Through a type alias, as in `U: Bx[T]` with `type Bx[X] is box->X`, the arrow got past that check, and `ponyc` crashed when it used the constraint. `ponyc` now rejects it with `constraint contains an arrow type; arrow types can't be used as type constraints`, as it already does for a tuple that reaches a constraint through an alias.
