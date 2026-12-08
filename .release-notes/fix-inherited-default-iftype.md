## Fix an `iftype` in an inherited default argument always taking its `then` branch

When a trait or interface method's default argument has an `iftype` on one of the method's own type parameters, such as `y: U8 = iftype X <: Bar then 10 else 30 end`, calls to the method on a type that inherits it took the `then` branch for every type argument. If the `then` branch used the narrowed type, ponyc crashed instead. Each call now takes the branch its type argument selects, as it does for a method written in the type itself:

```pony
trait val Bar

trait T
  fun f[X: Any val](x: X, y: U8 = iftype X <: Bar then 10 else 30 end): U8 =>
    y

primitive E is T

actor Main
  new create(env: Env) =>
    env.out.print(E.f[U8](1).string()) // prints 30; it used to print 10
```
