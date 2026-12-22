## Fix string literal folding changing calls to `add` and `add_partial`

The compiler joins adjacent string literals in a `+` chain, so `x + "a" + "b"` makes one call with `"ab"` instead of two. It did this without checking that `x` was a `String`. For any other type with an `add` method that takes a `String`, your program made one call where you wrote two:

```pony
class Log
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  fun ref add(s: String): Log =>
    _out.print(s)
    this

actor Main
  new create(env: Env) =>
    Log(env.out) + "a" + "b"
```

This program printed `ab`. It now prints `a` and `b` on separate lines. The same problem affected explicit calls such as `Log(env.out).add("a") + "b"`, including calls with named arguments. It also affected `+?`: `x +? "a" + "b"` made one `add_partial("ab")` call, so an error that `add_partial("a")` raises never happened.

The compiler now joins string literals only in a chain of `+` operators on a `String`, where the result is the same. `x + "a" + "b"` still makes a single call when `x` is a `String`. For any other type, your program makes each call that you wrote. An explicit `add` call is never joined.

Some programs that compiled because of this bug are now rejected. `"a" +? "b"` is an error because `String` has no `add_partial` method. Use `+` instead:

```pony
// Before
let s = "a" +? "b"

// After
let s = "a" + "b"
```

`x + "a" + "b"` is an error when the result of `x + "a"` has no `add` method that takes a `String`. To pass the joined literals in one call, put them in parentheses:

```pony
// Before
x + "a" + "b"

// After
x + ("a" + "b")
```
