## Fix errors and extra code for a `repeat` condition that can't be reached

If the body of a `repeat` always leaves the loop, the `until` condition can't run. `ponyc` generated no code for the condition itself, but it still compiled the types and methods that only the condition uses. You could also get errors for them, although the condition never runs. For example, this program didn't compile, because `Grow.apply` calls itself with a new type argument each time:

```pony
class C[A]

primitive Grow
  fun apply[A](): Bool => Grow.apply[C[A]]()

actor Main
  new create(env: Env) =>
    repeat
      env.out.print("once")
      break
    until Grow.apply[U8]() end
```

Code in such a condition could also turn off garbage collection in the method, for example if it consumed a variable that you still used after the loop. The program could use a lot more memory then.

Now `ponyc` still type checks the condition, but it doesn't compile the types and methods that only the condition uses. If an object literal in the condition is a primitive, its `_init` and `_final` still run.
