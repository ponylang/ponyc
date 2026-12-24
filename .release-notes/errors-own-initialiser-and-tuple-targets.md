## Improve the errors for a local used in its own initialiser and for tuples of fields that can't be assigned

When the initialiser of a local variable with a written type used that variable, the error only said that the variable was undefined. The error now names the variable and says that it's used inside its own initialiser. Take this program:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = x + 1
```

Before:

```
main.pony:3:17: can't use an undefined variable in an expression
    let x: U8 = x + 1
                ^
```

Now:

```
main.pony:3:17: can't use 'x' inside its own initialiser
    let x: U8 = x + 1
                ^
```

`ponyc` now also reports each field in a tuple of fields that you can't assign to. If `x` and `y` are `let` fields, `(p.x, p.y) = (1, 2)` used to give an error for `p.x` and nothing for `p.y`. Now both get an error.
