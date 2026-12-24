## Fix pony-lsp selection steps that end in the middle of an expression

When you expanded the selection, some steps ended in the middle of an expression, and others were missing:

- In a block without an `else`, such as `if n == 1 then x = n end`, the selection grew from `x` to `x =` and then to the whole `if`. Now it grows to `x = n` first.
- With an operator, there was a step such as `n +` before `n + 1`. With `x as U8`, there was a step `x as`.
- With `x(y)` and `x(y) = z`, there were steps such as `x(` and `(y) = z`.
- With several strings that are joined with `+`, there was a step such as `+ "b"`.
- With a method on a type, there was a step such as `Foo.` before `Foo.bar`.
- In an array literal, there was a step such as `[ n + 1` before `[ n + 1; n + 2 ]`.
- In a partial application, there were steps such as `foo(` and `this~foo(n`.
- In a `for` loop, there was a step that ended before the `do`, and one that ended before the `else`.
- From `object` or the `{` of a lambda, the first step was only that word or bracket. Now it's the whole literal.

If you go to the definition of a lambda's parameter that has no type, the range is only the parameter now. It could include the code after it.
