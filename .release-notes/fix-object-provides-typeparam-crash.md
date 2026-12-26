## Fix compiler crash when an object literal provides a type parameter or concrete type

Previously, `ponyc` crashed instead of reporting a type error when an object literal had a type parameter or its enclosing concrete type (`class`, `actor`, `primitive`, or `struct`, directly or through a type alias) in its `is` provides list:

```pony
primitive P
  fun f[A](x: A) => object is A end

class C
  fun f() => object is C end
```

`ponyc` now rejects these object literals with the standard `invalid provides type` error.
