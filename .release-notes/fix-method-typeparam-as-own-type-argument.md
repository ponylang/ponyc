## Fix a generic method's own type parameter used as its class's type argument

Inside a generic method of a generic class, a call through the class with the method's own type parameter as the type argument used the wrong parameter types. For example, inside `C`'s `fun f[A]`, the compiler gave the `x` parameter of `C[A].f[U8](...)` the type `U8`, the call's type argument, instead of `A`. The compiler accepted this program, and the program crashed at run time:

```pony
class C[X: Stringable val]
  fun f[A: Stringable val](a: A, x: X, depth: U8): String =>
    if depth > 0 then
      C[A].f[U8](1, 2, depth - 1)
    else
      x.string()
    end

actor Main
  new create(env: Env) =>
    env.out.print(C[String].f[String]("a", "ok", 1))
```

Subtype checks of `C[A]` inside that method went wrong the same way, and so did generic constructors called through `C[A]`. The compiler rejected correct code with this shape, such as passing `a` as `x` in the inner call (`argument not assignable to parameter`), or `let i: I[A] = C[A]` for an interface `I[X]` that has the same `f` as `C[X]` (`right side must be a subtype of left side`). It also accepted some subtype checks that are wrong. The compiler now gives `x` the type `A` in these cases, accepts the correct code, and rejects the program above.
