## Fix ponyc crashing or hanging on some intersection and union types

A call through an intersection type could make `ponyc` crash or never finish. It happened when another type in the program implemented only one member of the intersection, and its version of the method couldn't be used for that call:

```pony
trait val A
  fun f(x: U8): String

trait val B
  fun f(x: (U8 | None)): String

class val Both is (A & B)
  fun f(x: (U8 | None)): String => "both"

class val OnlyA is A
  fun f(x: U8): String => "only a"

actor Main
  new create(env: Env) =>
    go(env, Both)
    later(env)

  fun go(env: Env, x: (B & A)) =>
    env.out.print(x.f(None))

  fun later(env: Env) =>
    let a: A = OnlyA
    env.out.print(a.f(1))
```

It could also happen when the members of the intersection declared different result types for the method, or when only one of them declared it partial. It also depended on the order of the calls. The program above compiled if you swapped the two calls in `create`. It now compiles either way.

The same thing happened with a value of a union of one number type, or of `Bool`, with different capabilities:

```pony
let x: (U8 ref | U8 val) = U8(1)
let y: U8 box = x
```

This compiles now too.
