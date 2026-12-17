## Fix break values in discarded loops being treated as needed

The compiler previously treated the value expression of a `break` statement as used even when the target `while`, `repeat`, or `for` loop was in a discarded position. As a result, the compiler rejected valid programs when a discarded loop broke with `_`, an assignment to an uninitialised or consumed variable, or a `let` declaration. It also rejected discarded `break` values that combined a `struct` with another type, combined differing bare lambdas, produced an `iftype` result valid only under the `iftype`'s condition, chained `this.>m()` in a `struct`'s provided method, or auto-recovered a call with a non-sendable result.

For example, the compiler previously rejected both loops in this program:

```pony
struct S
  var v: U32 = 0

actor Main
  new create(env: Env) =>
    var c: Bool = true
    var x: U32
    while c do
      break if c then S else U32(0) end
    end
    while c do
      break (x = 1)
    else
      x = 0
    end
    None
```

The compiler now checks whether the result of the loop targeted by `break` is used, including when `break` appears inside a nested loop's `else` clause, a loop condition, a lambda capture initialiser, or a non-actor object literal field initialiser. Programs with discarded `break` values now compile.
