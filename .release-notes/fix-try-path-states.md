## Fix variable state in a try's else and then clauses

The compiler now decides the state of each variable in a `try` expression's `else` clause, in its `then` clause, and after the `try` from the paths that reach each point. Before, it built that state mostly from the end of the body, so some unsafe programs compiled and some safe ones were rejected.

The `else` clause runs when an error point in the body raises an error. It now sees each variable as it is at those error points. A consume on a branch that leaves the body by `error` now reaches the `else` clause. Before, this compiled and changed a `val` string through the `iso` reference that had been consumed to make it:

```pony
actor Main
  new create(env: Env) =>
    let x: String iso = recover String .> append("orig") end
    var keep: String val = ""
    try
      if env.args.size() < 100 then
        keep = consume x
        error
      end
    else
      x.append("-mutated")
    end
    env.out.print("keep=" + keep)
```

It now fails with "can't use a consumed local or field in an expression" at `x.append`. The same is true for the `then` clause, which also runs when a `return`, `break` or `continue` leaves the body or the `else` clause. A consume before such a jump now reaches the `then` clause. With `break` and a variable declared inside the loop, the old behaviour could crash the program.

A variable that the body assigns before every error point is now assigned in the `else` clause. This now compiles:

```pony
primitive P
  fun f(c: Bool) ? => if c then error end

actor Main
  new create(env: Env) =>
    var y: String
    try
      y = "a"
      P.f(env.args.size() < 100)?
    else
      env.out.print("else " + y)
    end
    env.out.print(y)
```

A `break` or `continue` that leaves a `try` runs its `then` clause on the way out. The state on that path now includes what the `then` clause does. If the clause consumes a variable from outside the loop, the compiler now reports "a then clause that this break passes through consumes 'y'" (or "this continue") at the jump. Before, the program compiled and code after the loop could use the consumed value. An assignment in the `then` clause now counts on the path of a `break` in a loop's condition or a `break` with a value, and on the path of a `return` from a constructor. The compiler checks that every field is defined after the last `then` clause the `return` runs, so this now compiles:

```pony
class C
  var a: U8
  new create(c: Bool) =>
    try
      if c then return end
      a = 1
    then
      a = 2
    end
```

A `break` or `continue` in a loop's `else` clause targets the enclosing loop. If a `try ... then` or a `with` block sat between the two loops, the compiled program skipped the `then` clause or the `dispose()` call. It now runs them, and a consume before such a `break` or `continue` reaches those `then` clauses.

Outside a loop, a variable that the body consumed can now be assigned again in the `else` clause, the body, or the `then` clause:

```pony
actor Main
  var keep: String val = ""
  new create(env: Env) =>
    let a: Array[U8] = [1]
    var x: String iso = recover String end
    try
      keep = consume x
      a(0)?
      x = recover String end
    else
      x = recover String end
    end
    x.append("ok")
```

Inside a loop, and in a loop inside a `try`, this still fails with "can't reassign to a consumed identifier in a try expression".

The new rules reject some programs that compiled before:

- a use in the `else` or `then` clause of a variable consumed on a path that reaches the clause, as in the first example
- a `then` clause that consumes a variable from outside a loop, when a `break` or `continue` runs the clause
- a `let` or `embed` field assigned before an error point and assigned again in the `else` clause
- a call in a `try` body or `else` clause that leaves out an argument whose default value can raise an error. Pass the argument explicitly. For a `for` loop, the message starts "a for loop calls this method without passing".
- some valid programs with a `try` or a `return` in a `repeat` loop's condition, where the loop's body can `continue`. The compiler treats a variable from outside the loop as if the body might not have assigned it before the condition runs.

This change doesn't fix a related problem with named arguments. The compiler checks them in the order they are written, but the program evaluates them in the order of the method's parameters, so a use and a consume in named arguments can still be checked in the wrong order.
