## Fix objects created in a loop having the same `digestof` in release builds

In a program compiled without `--debug`, each object that a loop created could have the same `digestof` as the one from the iteration before. This happened if the program took the digest in a function that wasn't inlined into the loop:

```pony
class Foo

primitive Callee
  fun \noinline\ digest(f: Foo box): USize =>
    digestof f

actor Main
  new create(env: Env) =>
    var same: USize = 0
    var prev: USize = 0
    var i: USize = 0
    while i < 10 do
      let d = Callee.digest(Foo)
      if d == prev then same = same + 1 end
      prev = d
      i = i + 1
    end
    env.out.print(same.string())
```

This printed `9`. It now prints `0`, as it already did with `--debug`, or if the `digestof` was in the loop itself.
