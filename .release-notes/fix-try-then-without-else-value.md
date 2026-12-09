## Fix a crash when a `try ... then` without `else` is used as a value

A `try` with a `then` clause and no `else` clause, used as a value, could crash ponyc while it generated code. For example:

```pony
trait T
  fun name(): String

class C is T
  fun name(): String => "C"

actor Main
  new create(env: Env) =>
    let x: (T | None) = try C then env.out.print("then") end
    match x
    | let t: T => env.out.print(t.name())
    end
```

This program now compiles and prints `then` and then `C`.
