## Fix control-flow expressions that choose between bare lambdas

When each branch of an `if`, `ifdef`, `iftype`, `match`, `while`, `for`, `repeat` or `try` was a bare lambda, the compiler gave the expression's value a union type, even when the bare lambdas had the same signature. A bare lambda can't be a member of a union. Calling the value compiled and then crashed at run time:

```pony
actor Main
  new create(env: Env) =>
    let r =
      (if env.args.size() > 1 then
        @{(n: U32): U32 => n + 1}
      else
        @{(n: U32): U32 => n + 2}
      end)(5)
    env.out.print(r.string())
```

Assigning the value to a variable without a declared type failed to compile with "right side must be a subtype of left side":

```pony
let f = if c then @{(n: U32): U32 => n + 1} else @{(n: U32): U32 => n + 2} end
```

When the branches are bare lambdas with the same signature, the value now has the bare lambda type of that signature, here `@{(U32): U32}`. Both programs compile and run. A branch can also be a variable that holds a bare lambda or has a bare lambda type.

When the branches have different bare lambda types and every branch fits the declared type of the variable, parameter or result that takes the value, the value has that type, as before. That includes a parameter of an FFI function. If nothing declares a type that every branch fits and the program uses the value, the compiler now reports "the branches of this expression have different bare lambda types":

```pony
// Error: the branches of this expression have different bare lambda types
let f = if c then @{(n: U32): U32 => n} else @{(n: U64): U64 => n} end
```

Some places that take a value don't declare a type for it, for example an operand of `is` or `isnt` and an assignment to `_`. A value whose branches have different bare lambda types compiled in those places before, by mistake: a union of bare lambdas isn't a type a value can have. It's now the same error:

```pony
// Error: the branches of this expression have different bare lambda types
_ = if c then @{(n: U32): U32 => n} else @{(n: U64): U64 => n} end
```
