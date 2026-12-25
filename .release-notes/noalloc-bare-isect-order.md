## Fix release builds rejecting bare `\noalloc\` calls on intersections

Release builds could reject a valid `\noalloc\` call to a bare method on an intersection when a member with wider parameter or result types appeared before a narrower member, such as `(I & T)` instead of `(T & I)`. In the example below, `P.f` allocated a heap box for `y` to match `I`'s `(U128 | None)` parameter even though `X` is constrained to `T`, whose `@m` takes `U128`:

```pony
trait T
  fun \noalloc\ @m(a: U128): U128

interface I
  fun @m(a: (U128 | None)): (U128 | None)

trait Impl is T
  fun \noalloc\ @m(a: (U128 | None)): U128 =>
    match a | let n: U128 => n else 0 end

class C is Impl
class D is Impl
class E is Impl
class F is Impl
class G is Impl

primitive P
  fun \noalloc\ f[X: T ref](x: X, y: U128): U128 => x.m(y)

actor Main
  new create(env: Env) =>
    P.f[(I & T)](C, 1)
    P.f[(I & T)](D, 1)
    P.f[(I & T)](E, 1)
    P.f[(I & T)](F, 1)
    P.f[(I & T)](G, 1)
```

`ponyc` now compiles bare method calls on intersections the same way regardless of member order, so release builds accept the same `\noalloc\` programs for `(I & T)` and `(T & I)`.
