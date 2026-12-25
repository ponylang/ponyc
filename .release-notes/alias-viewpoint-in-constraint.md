## Fix viewpoint types behind type aliases being accepted in constraints

A type parameter's constraint can't be a viewpoint type, such as `box->String ref`. The right side of `<:` in an `iftype` condition or guard can't be one either. `ponyc` reported an error when the viewpoint type was written there directly, but could accept it when it came through a type alias:

```pony
type W is box->String ref
type Id[X] is X

primitive P
  fun f[A: W](a: A) => None
  fun g[A: Id[box->String ref]](a: A) => None
  fun h[A](a: A): Bool => iftype A <: W then true else false end
```

All three methods are now errors, as they already were without the aliases. If your code has such a constraint, write the type that the viewpoint gives. Replace this:

```pony
type W is box->String ref

primitive P
  fun f[A: W](a: A) => None
```

with this:

```pony
primitive P
  fun f[A: String box](a: A) => None
```

You can still use such an alias for a parameter, a field, or a type argument of a class. That includes a class in a constraint, such as `Array[W]`.
