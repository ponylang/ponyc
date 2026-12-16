## Fix a variable assigned before a loop's only exit being reported as undefined after the loop

When a loop's `else` clause ends with a jump such as `return` or `error`, a `break` with a value is the only way past the loop. The compiler rejected a read, after the loop, of a variable that every such `break` assigns first:

```pony
actor Main
  new create(env: Env) =>
    let c = env.args.size() > 0
    var y: String
    let r = while c do
      y = "x"
      break USize(0)
    else
      return
    end
    env.out.print(y)
```

```
main.pony:11:19: can't use an undefined variable in an expression
```

This program now compiles. The same holds for a `for` loop, for a `repeat` loop whose body doesn't reach its end and whose `else` clause ends with a jump, and for a consumed variable that is assigned again before each `break`. A variable that some `break` with a value doesn't assign first is still reported as undefined.
