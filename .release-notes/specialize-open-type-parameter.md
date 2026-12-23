## Fix rejected `iftype` specializations on type parameters with a capability set or no constraint

You couldn't write an `iftype` specialization of a method that has a type parameter with a capability set in its constraint, such as `#read` or `#any`:

```pony
class Reader
  fun size[A: Any #read](a: A): USize => 0
  fun size[A: Any #read](a: A): USize iftype A <: String val => a.size()
```

`ponyc` said that the "specialization type parameter constraint does not match the default", even though the two are the same. This compiles now.

A type parameter with no constraint worked, until a guard compared it with another type parameter. A later specialization was then "unreachable", even if it wasn't:

```pony
class Pair
  fun f[A, B](): U8 => 0
  fun f[A, B](): U8 iftype B <: A => 1
  fun f[A, B](): U8 iftype A <: U8 and B <: U16 => 2
```

`Pair.f[U8, U16]()` runs the last one now.

If a type parameter has no constraint in the method without a guard, it can't have one in a specialization either. `ponyc` accepted some of those before, and it could crash on them. Move the constraint into the guard instead. For `fun f[A: U8](): U8 iftype A <: U8`, write `fun f[A](): U8 iftype A <: U8`.

The same goes for two constraints that only look the same to a value, such as `Any tag` and `(Foo iso | Any tag)`. `ponyc` accepted a specialization with one of those in place of the other, and the specialization could then hand out two `iso` references to one object. Give both methods the same constraint. That includes a class that overrides the method without a guard, and inherits its specializations from a trait.
