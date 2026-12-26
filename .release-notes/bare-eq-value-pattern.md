## Fix `match` patterns whose type has a bare `eq`

A value pattern in a `match` is compared with the matched value by calling the pattern's `eq` method. A bare `eq`, one declared with `fun @eq`, did not work there. Most patterns with one were rejected with the error "eq cannot be called on this pattern", although `==` accepted the same values:

```pony
class P
  let x: U32
  new create(x': U32) => x = x'
  fun @eq(that: P box): Bool => that.x == 1

actor Main
  new create(env: Env) =>
    let c = P(1)
    let p: (P | None) = c
    env.out.print(match p | c => "equal" else "not equal" end)
```

A pattern with the type `iso^`, such as a call to a `new iso` constructor, was not rejected. Such a pattern called `eq` with the wrong arguments, and the result of the match was undefined. The compiler crashed on a pattern with the type `trn^`, and on some patterns whose type is an intersection.

All of these patterns now compile and call the bare `eq`. The program above prints `equal`.
