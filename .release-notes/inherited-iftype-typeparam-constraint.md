## Fix `iftype` method specializations when another type parameter's constraint mentions the guarded one

`ponyc` rejected a method with an `iftype` specialization when the constraint of one of its type parameters mentioned the type parameter in the guard, with "specialization type parameter constraint does not match the default". This program now compiles and prints `1`:

```pony
trait T
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: U8 => 1

class C is T

actor Main
  new create(env: Env) =>
    env.out.print(C.f[U8, U8]().string())
```
