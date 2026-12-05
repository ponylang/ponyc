## Fix `and` and `or` not short-circuiting on an alias of `Bool`

When the left side of `and` or `or` had a type that is an alias of `Bool`, the right side always ran, even when the left side's value alone gave the result. A guard such as `ready and risky()` called `risky()` even when `ready` was false.

```pony
type MyBool is Bool

actor Main
  new create(env: Env) =>
    let ready: MyBool = false
    ready and risky(env)

  fun risky(env: Env): Bool =>
    env.out.print("risky ran")
    true
```

Before, this printed `risky ran`. Now it prints nothing. The right side of `and` runs only when the left side is `true`, and the right side of `or` only when the left side is `false`, the same as for `Bool`.

Operators on a value whose type is an alias of a number or `Bool` also evaluated the right operand before the left one, the reverse of the type the alias names. With `var x: MyI = 1` and `type MyI is I32`, `x + (x = 5)` gave `6` instead of `2`. These operators now evaluate the left operand first, the same as for the type the alias names.
