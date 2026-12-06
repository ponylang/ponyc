## Fix a crash when assigning a type-parameter field read through a receiver that isn't `ref`

`ponyc` crashed instead of reporting a type error when an assignment's right side read a field whose type is a type parameter through a `box`, `val`, `trn` or `iso` receiver:

```pony
class C[T: Any ref]
  var f: T
  var g: T

  new create(f': T, g': T) =>
    f = consume f'
    g = consume g'

  fun ref q(o: C[T] box) =>
    f = o.g
```

`o.g` has the type `box->T`, which isn't a `T`. `ponyc` now reports "right side must be a subtype of left side", with a note that the receiver viewpoint-adapts the field's type.
