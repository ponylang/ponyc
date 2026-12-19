## Fix a false "not assigned" error caused by code that can't run

When the compiler checked that a local variable is assigned, a `break`, `return`, or `error` in a clause that can't run, such as the `else` clause of a `repeat` loop that has no `break` or `continue`, still counted as a way out of the code around it. That could make the compiler report the local as not assigned on a path that never runs, or crash:

```pony
actor Main
  new create(env: Env) => f()

  fun f(): U8 =>
    var x: U8
    while true do
      repeat
        x = 1
        return x
      until true
      else
        break 0
      end
    else
      x = 2
      return x
    end
```

This program now compiles. The same change means that when every path that can run leaves a method or block with a local unassigned, code after those paths no longer counts as assigning it. The compiler now rejects a method like this one:

```pony
actor Main
  new create(env: Env) => f()

  fun f() =>
    var k: U8
    try
      return
    then
      None
    end
    k = 1
```

The `try` returns on every path, so `k = 1` can't run and `k` is never assigned. Assign the local before the paths that leave, and remove the code that can't run:

```pony
  fun f() =>
    var k: U8 = 1
    try
      return
    then
      None
    end
```
