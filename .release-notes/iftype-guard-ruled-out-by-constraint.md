## Fix `ponyc` missing some `iftype` guards that can never hold

`ponyc` never selects a method specialization whose guard no type can satisfy, and a type that inherits one doesn't have to give it a body. But `ponyc` missed a guard when the reason that it can't hold is how its type parameters depend on each other. In this program, `X` is an `Array[P] val`, so `P <: U8` and `X <: Array[String] val` can't both be true:

```pony
trait T[P: Any val]
  fun f[X: Array[P] val](): U8 => 0
  fun f[X: Array[P] val](): U8 iftype P <: U8 and X <: Array[String] val

class C[P: Any val] is T[P]

actor Main
  new create(env: Env) =>
    env.out.print(C[U16].f[Array[U16] val]().string())
```

`ponyc` rejected `C` with "no body found for method 'f'". Now it compiles the program, which prints `0`. `ponyc` also no longer reports an error for such a specialization when a type provides the trait twice, with different type arguments.
