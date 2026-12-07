## Fix a variable left unassigned by a `break` with a value

A `break` with a value in a loop body leaves the loop without running the rest of the body or the `else` clause. The compiler didn't account for that, so code after the loop could use a variable that the `break` skipped assigning:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String ref
    let r = while true do
      if c then break USize(1) end
      y = String
      break USize(0)
    else
      y = String
      USize(0)
    end
    y.append("boom")
```

This compiled and crashed at run time. It now fails to compile with "can't use an undefined variable in an expression" at `y.append`. The same applies to a variable consumed before the loop that the `break` skipped assigning again, to a field a constructor's loop skipped assigning, and to `repeat` and `for` loops.
