## Fix bare lambdas and `__loc` clashing with `use` aliases

A bare lambda failed to compile in a file with an alias called `create`, with "can't reuse name 'create'". `__loc` failed in a file with an alias called `create`, `file`, `line`, `pos`, `type_name` or `method_name`. That included each call of a method that has `__loc` as a default argument. For example, this did not compile:

```pony
use file = "files"

actor Main
  new create(env: Env) =>
    env.out.print(__loc.line().string())
```

Names that differ from these only by case had the same problem. A bare lambda also couldn't have a parameter, a local or a method called `create`, as in `@{(create: U32): U32 => create}`. All of these compile now.

Bare lambdas, `__loc` and partial applications no longer have a `create`. If nothing was captured, `f.create()` gave you the same value as `f`, so use `f`. For a partial application with a receiver or bound arguments, `create` took those and made a new partial application:

```pony
class Adder
  let _n: U64
  new create(n: U64) => _n = n
  fun add(m: U64): U64 => _n + m

actor Main
  new create(env: Env) =>
    let f = Adder(1)~add()
    let g = f.create(Adder(100))
    env.out.print(g(1).string())
```

Write that second partial application instead:

```pony
class Adder
  let _n: U64
  new create(n: U64) => _n = n
  fun add(m: U64): U64 => _n + m

actor Main
  new create(env: Env) =>
    let f = Adder(1)~add()
    let g = Adder(100)~add()
    env.out.print(g(1).string())
```

These values are also no longer a subtype of an interface that has a `create`, such as `interface val Makeable` with `new val create()`. So you can't assign them to it, or use them where a type parameter asks for it.
