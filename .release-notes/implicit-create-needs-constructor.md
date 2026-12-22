## Require a constructor when a program uses a type as a value

Using a type as a value, as in `T` or `T(...)`, calls the type's constructor `create`. So does `T.f()`, unless `f` is itself a constructor or a bare function. If `create` was a bare function (`fun @create`), `ponyc` called that function and used its result. `T.f()` then called `f` on the result and not on a `T`. This program printed `42`:

```pony
class T
  new make() => None
  fun @create(): U8 => 42
  fun string(): String => "from T"

actor Main
  new create(env: Env) =>
    env.out.print(T.string())
```

`ponyc` now reports "create is not a constructor on this type", as it already did for any other `create` that isn't a constructor. `T.create()`, `T~create()` and `addressof T.create` still work. To call the bare function, write `T.create()`. To make a `T`, call one of its constructors, as in `T.make()`.

Before:

```pony
class T
  new make() => None
  fun @create(): U8 => 42

actor Main
  new create(env: Env) =>
    let n: U8 = T
    env.out.print(n.string())
```

After:

```pony
class T
  new make() => None
  fun @create(): U8 => 42

actor Main
  new create(env: Env) =>
    let n: U8 = T.create()
    env.out.print(n.string())
```
