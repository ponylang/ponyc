## Fix a compiler crash when an object literal provides a trait that has an error

ponyc could crash with an assertion failure when an object literal provided a trait that had an error and ponyc checked the literal before the trait. This could happen when the literal was in a default argument, for example one that a call uses, or in an array literal whose type is `iso`, `trn`, or `val`, or a union of array types. For example, ponyc crashed on this program instead of reporting the error in `T`:

```pony
trait U
  fun m(): Array[Any val] iso^ => [object val is T end]

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
```

ponyc now reports the error in `T`. In those same places, ponyc now also stops at the first error inside an object literal, a lambda, or an `as` expression. It used to go on and report later errors in the same build. It now reports them after you fix the first one.
