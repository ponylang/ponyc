## Fix `recover` lifting an outer reference through a tuple element or `.>`

Inside `recover`, a non-sendable local, parameter or `this` from outside the `recover` is a `tag` when code uses it as a value. The compiler didn't apply that rule to two forms, so `recover` could lift the outer reference itself to `val` or `iso` while code outside still held it as a `ref`.

The first form reads an element of an outer tuple:

```pony
actor Main
  new create(env: Env) =>
    let s: String ref = String .> append("immutable")
    let t: (String ref, U8) = (s, 1)
    let v: String val = recover val t._1 end
    env.out.print("before=" + v)
    s.append("-MUTATED")
    env.out.print("after=" + v)
```

This printed `before=immutable` and then `after=immutable-MUTATED`.

The second form chains a method with `.>`, whose result is the receiver:

```pony
class Cell
  var n: U8 = 0
  fun ref bump(): U8 => n = n + 1

actor Main
  new create(env: Env) =>
    let outer: Cell ref = Cell
    let c: Cell iso = recover iso outer.>bump() end
    let v: Cell val = consume c
    outer.n = 99
    env.out.print("v.n=" + v.n.string())
```

This printed `v.n=99`.

Now a non-sendable element of an outer tuple, and the result of `.>` on a non-sendable outer reference, are `tag` when code uses them as a value inside `recover`. Both programs above are now compile errors. Code that binds such an element or chain result to a local inside the `recover` now gets a `tag` local, as it already does when it binds the outer reference itself. Code can call a method on such an element or chain result only when the method's arguments and result are all sendable, as on the outer reference itself. For a `.>` chain result this check is new: a method call on it that takes a non-sendable argument or returns a non-sendable result is now a compile error.
