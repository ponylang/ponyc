## Fix `break` computing its value after the `then` clauses run

A `break` with a value ran the `then` clauses of the `try` blocks it left, and the `dispose()` calls of the `with` blocks it left, before it computed the value. A `return` computes its value first. If a `then` clause consumed or changed a variable that the value read, the value came from the variable after that change. A value read from a consumed `iso` this way was garbage. If computing the value raised an error, the `then` clause or the `dispose()` call ran a second time on the way to the error handler, and a `return` inside the value ran them a second time on the way out of the method. Now a `break` computes its value first, as a `return` does:

```pony
let v = while true do
  var x: String iso = recover String .> append("ab") end
  try
    break x.size() // Now 2. Before, it read `x` after the then clause.
  then
    keep = consume x
  end
  0
else
  0
end
```
