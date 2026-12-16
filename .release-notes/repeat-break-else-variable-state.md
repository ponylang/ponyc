## Fix variable state tracking for `repeat` loop breaks and `else` clauses

When a `repeat` loop body ended with a `break` without a value, the compiler ignored variable state changes in the loop's `else` clause. A variable consumed in the `else` clause stayed usable after the loop even though `break` without a value runs the `else` clause:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 5
    var x: String iso = recover String end
    var y: String
    repeat
      y = "x"
      break
    until c else
      let q = consume x
      None
    end
    env.out.print(x.size().string())
```

The compiler now rejects this program because `x` is consumed on the path through the `else` clause. A variable defined in the `else` clause is now accepted after the loop when every other exit past the loop also defines it. When no reachable `continue` exists, a variable defined before every `break` without a value is now accepted in the `else` clause, and after the loop when every other exit also defines it.

When a `repeat` loop's only reachable exits are `break` expressions with values and nothing reaches the `else` clause (no reachable `continue` and no reachable `break` without a value), the compiler no longer treats the unreachable `else` clause as a path past the loop. A variable defined before every such `break` is now accepted after the loop even when the `else` clause is omitted or produces a value:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String
    let r = repeat
      if c then y = "x"; break USize(0) else return end
    until true end
    env.out.print(y)
```

When a `repeat` loop's body never falls through and has no `continue`, its `until` condition is statically unreachable. A `break` or `continue` in that condition no longer prevents the compiler from reporting `unreachable code` after the loop or widens the loop's type. An untyped literal in a `break` there is now rejected with `could not infer literal type, no valid types found`.
