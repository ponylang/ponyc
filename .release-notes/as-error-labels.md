## Fix swapped type labels in `as` errors

When an `as` isn't possible because of capabilities or because a struct has no type descriptor, the error lists a "match type" and a "pattern type". The two were the wrong way round, and the opposite of what the same labels mean in the errors for `match`.

```pony
class A

primitive P
  fun f(x: (A ref | None)): A val ? =>
    x as A val
```

For this program, the compiler reported `A val` as the match type and `(A ref | None val)` as the pattern type. The match type is now the type of the expression, `(A ref | None val)`, and the pattern type is the type after `as`, `A val`.
