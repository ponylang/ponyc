## Fix numbers getting a type from an assignment that might not have a value

When you don't use the result of an `if`, a number in one branch can get its type from another branch. An assignment gives its old value, so an assignment to a `U8` variable gives the type `U8`. An assignment to a variable without a value has no old value and gives no type.

The compiler accepted some programs where the variable might not have a value:

```pony
actor Main
  new create(env: Env) =>
    let args = env.args.size()
    var x: U8

    if (args > 1) and (x = 1; true) then
      env.out.print("more than one")
    end

    // `x` has no value here when there is only one argument.
    if args > 2 then x = 2 else 3 end
    x = 4
```

The compiler now reports `Cannot infer type of unused literal` for the last `if`. The same is true after a `match` without an `else` that doesn't give the variable a value in every case, in the `then` clause of a `try` that a `return` can leave after the program consumes the variable, and for a field in a constructor. To fix the error, give the number a type, such as `U8(3)`, or remove it.

The compiler also rejected some programs where the variable or field always has a value, and it now accepts them:

```pony
actor Main
  new create(env: Env) =>
    let args = env.args.size()
    var x: U8

    repeat
      if args > 1 then
        x = 1
        continue
      else
        x = 2
        continue
      end
    until args > 0 else None end

    if args > 2 then x = 3 else 4 end
    env.out.print("done")
```
