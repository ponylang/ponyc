## Fix false compile errors on deeply nested types

`ponyc` could reject a valid program that used a generic type nested five or more levels deep, such as this one:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[Array[Array[Array[Array[U8]]]]]
    env.out.print(a.size().string())
```

This failed with "right side must be a subtype of left side". It compiles now.

The same could happen with type aliases that refer to each other, when one was nested inside a type argument:

```pony
type E0 is (None | Array[E0] | Array[E1])
type E1 is (U8 | Array[E1] | Array[E2])
type E2 is (U16 | Array[E2] | Array[E3])
type E3 is (U32 | Array[E3] | Array[E0])

class G[T]

actor Main
  new create(env: Env) =>
    let g = G[Array[Array[E0]]]
```

This failed with "type argument is outside its constraint". It compiles now too.

`ponyc` can still reject a valid program when it compares two types that nest five or more levels deep and aren't written the same way. With `type Byte is U8`, it rejects an `Array[Array[Array[Array[Array[U8]]]]]` where an `Array[Array[Array[Array[Array[Byte]]]]]` is needed. It can also reject a deeply nested class where a deeply nested interface is needed, and a lambda type that you write out on both sides. For the lambda type, a type alias that you use on both sides works.
