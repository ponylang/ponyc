## Fix compiler crash on a number literal operator whose right operand jumps away

The compiler crashed when a number literal was the left operand of an operator, or the receiver of a method call, and the right operand or argument was an expression that always jumps away, such as a `return` or an `error`:

```pony
actor Main
  new create(env: Env) =>
    f()

  fun f(): U32 =>
    1 + (return 1)
```

The compiler now reports "an argument can't be an expression that jumps away with no value", the same error as when the left operand has a type, as in `U32(1) + (return 1)`.
