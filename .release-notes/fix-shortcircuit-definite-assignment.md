## Fix definite assignment for `var` locals assigned on the right-hand side of `and` or `or`

Previously, `ponyc` accepted programs that assigned an uninitialized `var` local on the right-hand side of a short-circuiting `and` or `or` expression without assigning the variable on every path through its scope. `ponyc` also accepted these programs when the right-hand side consumed the variable after assigning it.

`ponyc` now rejects such programs. For example, both of the following fail to compile with `Local variable k is not assigned a value in all code paths`:

```pony
actor Main
  new create(env: Env) =>
    var k: U8
    let b = (env.args.size() > 1) and (k = 1; true)
```

```pony
class iso K

primitive Sink
  fun apply(k: K iso) => None

actor Main
  new create(env: Env) =>
    var k: K iso
    let b = (env.args.size() > 1) and (k = K; Sink(consume k); true)
```

To fix affected code, declare the variable inside the right-hand side that uses it, initialize it at declaration, or assign it on every path through its scope.
