## Reject bare lambdas that can't run in `runtime_override_defaults`

`Main.runtime_override_defaults` runs before the runtime starts, so it can only call functions on primitives. `ponyc` didn't check that for the body of a bare lambda. A program like this one compiled, and then crashed before `create` ran:

```pony
use @bsearch[Pointer[None]](key: USize, base: USize, n: USize, size: USize,
  compare: @{(USize, USize): I32})

actor A
  be go() => None

actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    @bsearch(1, 1, 1, 1, @{(key: USize, element: USize): I32 =>
      A.go()
      0
    })
```

`ponyc` now reports an error for `A.go()`. This goes for every bare lambda that `runtime_override_defaults` creates, and for the ones that the functions it calls create. It makes no difference whether anything calls the lambda, or whether C only calls it later, after the runtime has started.
