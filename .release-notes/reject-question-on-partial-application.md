## Reject `?` on a partial application

A `?` after a partial application was accepted:

```pony
class C
  fun h(x: U8) => None

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let k = c~h()?
```

Forming a partial application doesn't call the method, so it can't raise an error, and the `?` marked nothing. It now fails to compile with "a partial application can't raise an error, so it can't be marked with '?'; remove it". This applies to functions, behaviours, constructors and bare methods, whether or not the method is partial.

To fix code that hits this, remove the `?`. If the method is partial, the partial application's result is partial, so mark the calls to it instead:

```pony
class C
  fun p(x: U8): U8 ? =>
    if x == 0 then error end
    x

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let k = c~p()
    try k(1)? end
```
