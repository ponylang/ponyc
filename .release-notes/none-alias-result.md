## Fix `ponyc` rejecting some functions that return `None`

`ponyc` ignores the value of the last expression in a function that returns `None`. It didn't do that when the return type was a type alias for `None`, such as `Unit` here:

```pony
type Unit is None

actor Main
  new create(env: Env) =>
    greet(env)

  fun greet(env: Env): Unit =>
    let name = "Pony"
    env.out.print("Hello, " + name)
    name.size()
```

`ponyc` reported `function body isn't the result type` for `greet`. It now accepts the function, and treats an alias for `None` like `None`. The same goes for a viewpoint such as `this->None`.

If the whole body of such a function is a string, the string is now its docstring, as it is with `None`.

`ponyc` also rejected functions such as `fun f(x: None ref): None ref => x`, which return the value of their body as a `None ref`, `None iso` or `None trn`. They now compile.
