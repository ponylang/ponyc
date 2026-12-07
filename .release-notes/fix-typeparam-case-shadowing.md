## Reject type parameters that shadow visible types by case or when unused

Previously, `ponyc` accepted a type parameter whose name differed only by case from a `builtin` type, an unaliased imported type, or a type declared later in the same package. It also accepted an unused type parameter with an explicit constraint (such as `class D[String: Any val]`) even when its name matched a visible type exactly or differed only by case. `ponyc` now rejects all of these with `type parameter shadows existing type`. Rename the type parameter so it does not match any visible type regardless of case.

Before:

```pony
class C[StrinG]
  fun f(x: StrinG): StrinG => x

class D[String: Any val]
```

After:

```pony
class C[T]
  fun f(x: T): T => x

class D[T: Any val]
```
