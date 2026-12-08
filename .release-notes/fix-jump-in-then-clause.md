## Fix a `break` or `continue` in a `then` clause that a jump runs

A `return` inside a loop in a `try`'s body or `else` clause runs the `try`'s `then` clause on the way out. If that `then` clause had its own `break` or `continue`, the compiled code sent it to the loop around the `return`, not the loop around the `try`. The `then` clause could then run more than once:

```pony
class R
  let log: Array[String] = Array[String]

  fun ref f(n: USize) =>
    var outer: USize = 0
    while outer < 3 do
      outer = outer + 1
      try
        while true do
          if n < 100 then return end
        end
      then
        log.push("then")
        if outer < 100 then break end
      end
      log.push("after")
    end
    log.push("fell")
```

`R.f(0)` logged `then`, `then` and `fell`. A `break` or `continue` in a `then` clause now targets the loop around the `try`, as it does when the `then` clause runs on the normal path, and it takes the place of the `return`. `R.f(0)` now logs `then` and `fell`.
