## Fix `break` and `continue` in a loop's condition

The compiler now checks a `break` or `continue` in a `while` or `repeat` condition as leaving or restarting that loop, the same as one in its body.

At the top level of a method, a `break` or `continue` in a condition failed to compile with "must be in a loop":

```pony
var n: USize = 0
while (if n > 2 then break end; n = n + 1; true) do None end
```

This now compiles, and the `break` leaves the `while`.

Inside another loop, the compiler checked the condition's `break` as if it left the outer loop. A variable that the `break` skipped assigning could then be used after the inner loop or in its `else` clause. That compiled and could crash at run time:

```pony
class H
  var keep: String val = ""

  fun ref g(c: Bool) =>
    var n: USize = 0
    while n < 1 do
      n = n + 1
      var y: String iso = recover String .> append("orig") end
      keep = consume y
      while (if c then break end; y = recover String end; false) do
        None
      end
      y.append("-mutated")
    end
```

This now fails to compile with "can't use a consumed local or field in an expression" at `y.append`, because the `break` can leave before `y` is assigned again.

Assigning a `let` or `embed` field in a loop's condition compiled when the loop wasn't inside another loop's body, and assigned the field on every iteration:

```pony
class C
  let f: USize

  new create(b: Bool) =>
    while (f = 0; b) do None end
```

This now fails to compile with "can't assign to a let field in a loop" ("can't assign to an embed field in a loop" for an `embed` field), as it does in a loop body.

A lambda given as a `break` value in an inner loop's condition couldn't infer its parameter types from the loop's type. Now it can.

A loop's condition also follows the same rule as its body for consumes. You can consume a variable from outside the loop in the condition if you assign it again before the condition ends and before any `break` or `continue`. Before, any such consume was rejected with "can't consume from an outer scope in a loop condition". A consume that isn't restored in time is now reported as "identifier '...' is consumed when the loop exits".

`ponyc` also crashed when a loop could exit with `this` or a field path such as `inner.c` consumed, for example `while true do consume this end` or `inner.c = (consume inner.c; break)` in a loop body. It now reports "identifier 'this' is consumed when the loop exits" or "identifier 'inner.c' is consumed when the loop exits".
