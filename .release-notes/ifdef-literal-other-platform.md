## Fix compiling object literals and lambdas for another platform

If you choose between two object literals or lambdas with an `ifdef`, only the one for the platform you compile for can be used. The compiler put the code of both in the program. This didn't link on Linux, because `only_windows` doesn't exist there:

```pony
use @only_windows[I32]()

actor Main
  new create(env: Env) =>
    let a =
      ifdef windows then
        {(): I32 => @only_windows()}
      else
        {(): I32 => 5}
      end
    env.out.print(a().string())
```

The code of the other literal is left out now. A literal in a default argument is still compiled for every platform.
