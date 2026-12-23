## Fix calling a generic `apply` on a type parameter

`Foo[U8](1)` creates a `Foo` and calls its generic `apply` with the type argument `U8`, if `Foo` itself isn't generic. With a type parameter in place of `Foo`, that was an error:

```pony
trait Identity
  new val create()
  fun apply[X: Any val](x: X): X => x

class G[A: Identity val]
  fun f(): U8 => A[U8](1)
```

`ponyc` said that it "can't qualify a type parameter with type arguments". This compiles now.
