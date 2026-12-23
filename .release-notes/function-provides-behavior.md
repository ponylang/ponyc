## Fix crashes when a function provides a behavior

A `fun tag` can provide a behavior of an interface or a trait. If generic code called that behavior and the type argument was an actor with the function, `ponyc` crashed:

```pony
interface tag Runs
  be run(x: String)

actor A
  fun tag run(x: String) => None

actor Main
  new create(env: Env) =>
    go[A](A)

  fun go[T: Runs tag](a: T) =>
    a.run("hi")
```

The same happened when a default method body from an interface or a trait called the behavior on an actor with the function. The call now runs the function.

If the call ran a function of a class, the program compiled. But in a chained call whose value was used, as in `let x = make() .> run("hi")`, the garbage collector could free the object that `make()` returned while the program was still using it. That object now stays alive. The garbage collector no longer runs during a call like that, so a long-running call can use more memory than before.
