## Fix compiler crash when a call infers its type argument and leaves out a `__loc` argument

`ponyc` crashed when it had to infer a call's type arguments and the call also left out an argument with the default `__loc`:

```pony
primitive Check
  fun apply[T: Stringable #read](value: T, loc: SourceLoc = __loc): String =>
    value.string() + " at line " + loc.line().string()

actor Main
  new create(env: Env) =>
    env.out.print(Check(env.args.size()))
```

Calls like this now compile, and the argument is the location of the call. If you worked around the crash by writing the type argument, as in `Check[USize](env.args.size())`, you no longer need to.
