## Fix automatic constructor recovery accepting non-constructor expressions

Automatic constructor recovery now applies only to direct constructor calls, parenthesized constructor calls, and object or lambda literals.

Previously, when a multi-statement sequence or compound expression started with a constructor call whose arguments were safe to auto-recover (such as the first statement of a sequence, the condition of an `if`, the matched value of a `match`, or the receiver of a field access), the compiler lifted the capability of the entire enclosing expression to `iso`, `trn`, or `val`. Because the compiler lifted that capability, a program could alias an existing `ref` value as `iso`, `trn`, or `val` and mutate the value through the original reference:

```pony
actor Main
  new create(env: Env) =>
    let a: Array[U8] ref = [1]
    let v: Array[U8] val = (String.create(); a)
    a.push(2) // previously mutated `v`
```

Multi-statement sequences, `try`, `if`, `match`, `while`, `repeat`, `as`, tuple element reads, and field accesses on constructors are no longer automatically recovered. Wrap compound expressions that produce isolated values in an explicit `recover ... end` block instead.
