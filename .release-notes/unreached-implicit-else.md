## Fix a missing `else` counting when nothing can reach it

When a `repeat` or a `try ... then` has no `else`, `ponyc` adds an `else None` to it. That `else` is only part of your program if something can reach it. In two cases, `ponyc` counted it when nothing could.

The first case is a `repeat` that always leaves the loop through a `match` in its body. A `continue` in the condition added `None` to the type of the loop, but the condition can never run. This program was rejected, and it compiles now:

```pony
actor Main
  new create(env: Env) => None

  fun f(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else true end
      end
    x
```

The second case is a `try ... then` with a body that can't raise an error. Its type no longer includes `None`, so this compiles now:

```pony
let x: U8 = try U8(1) then None end
```

`ponyc` also finds more code that can't run. Here, the body always returns, so `f = 1` is now "unreachable code":

```pony
class C
  var f: U8 = 0

  fun ref g() =>
    try
      return
    then
      None
    end
    f = 1
```

Delete such code. This program does the same:

```pony
class C
  var f: U8 = 0

  fun ref g() =>
    try
      return
    then
      None
    end
```

If you have a `try ... then` with a body that can't raise an error, code that expects the `None` can now be an error too:

- For a `match` on the result with a case for `None`, or with an `else` that only `None` could reach, delete the case or the `else`.
- For `is None` or `as U8` on the result, delete the test or the cast.
- For `var x = try U8(1) then None end` with a later `x = None`, give the variable a type: `var x: (U8 | None) = ...`.

If the body also always jumps away, the `try` has no value. You can't use it as one, as in `f(try return then None end)`, and it can't be the end of a `then` clause. Write the jump as a statement of its own instead.

If a `try` that always jumps away is the body of a `repeat`, the `until` condition can't run. A `break` with a value in it no longer adds to the type of the loop, and `break 7` there is an error, because nothing gives the `7` a type. Write `break U8(7)`, or `until true`.

A `break` with a value in a condition that can't run could also crash the compiler when the condition had a `continue` too. That's fixed.
