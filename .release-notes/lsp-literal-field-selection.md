## Fix pony-lsp leaving out the field when you expand the selection in an object literal

If you expanded the selection from the initializer of a field in an object literal, it grew from the initializer to the whole literal. If you started at the name of the field, it grew to the field without its initializer. Now there's a step for the field, and it includes the initializer:

```pony
let o = object
  let k: U8 = if true then 1 else 2 end
  fun f(): U8 => k
end
```

From the `1`, the selection now grows to the `if`, to `let k: U8 = if true then 1 else 2 end`, and then to the literal.

These cases are fixed too:

- A named capture of a lambda, such as `x = y + 1` in `{()(x = y + 1) => x}`, didn't have a step.
- If an object literal or a lambda uses a variable from outside, the selection from the first use of the variable left out the expressions and the method around it.
- If you go to the definition of a field in an object literal or of a named capture, the range now includes the initializer.
